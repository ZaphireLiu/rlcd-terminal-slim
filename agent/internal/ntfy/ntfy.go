// Package ntfy implements the ntfy metadata/selection rules and a long-lived
// JSON stream client with reconnection.
package ntfy

import (
	"bufio"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"net/url"
	"strings"
	"time"
	"unicode/utf8"

	"rlcd-agent/internal/config"
)

const (
	FallbackTTLS = 450
	MaxTTLS      = 86400
	MaxTextBytes = 127
)

type Candidate struct {
	Priority int
	Time     int64
	Expire   int64
	Text     string
	seq      int
}

type Selector struct {
	cands []Candidate
	seq   int
}

func (s *Selector) Add(c Candidate) {
	s.seq++
	c.seq = s.seq
	s.cands = append(s.cands, c)
}

// Best prunes expired candidates (expire < now) and returns the best one:
// priority desc -> time desc -> first inserted wins on ties.
func (s *Selector) Best(now int64) (Candidate, bool) {
	kept := s.cands[:0]
	for _, c := range s.cands {
		if c.Expire < now {
			continue
		}
		kept = append(kept, c)
	}
	s.cands = kept
	var best Candidate
	found := false
	for _, c := range s.cands {
		if !found || c.Priority > best.Priority ||
			(c.Priority == best.Priority && c.Time > best.Time) {
			best = c
			found = true
		}
	}
	return best, found
}

func rawString(m map[string]json.RawMessage, key string) (string, bool) {
	raw, ok := m[key]
	if !ok {
		return "", false
	}
	var s string
	if err := json.Unmarshal(raw, &s); err != nil {
		return "", false
	}
	return s, true
}

func rawNumber(m map[string]json.RawMessage, key string) (float64, bool) {
	raw, ok := m[key]
	if !ok {
		return 0, false
	}
	var f float64
	if err := json.Unmarshal(raw, &f); err != nil {
		return 0, false
	}
	return f, true
}

func normalizeText(s string) string {
	b := []byte(s)
	for i, c := range b {
		if c == '\r' || c == '\n' {
			b[i] = ' '
		}
	}
	if len(b) > MaxTextBytes {
		b = b[:MaxTextBytes]
		for len(b) > 0 && !utf8.Valid(b) {
			b = b[:len(b)-1]
		}
	}
	return string(b)
}

// ParseMessageLine applies the firmware's ntfy metadata rules to one NDJSON line.
func ParseMessageLine(line []byte) (Candidate, bool) {
	line = []byte(strings.TrimRight(string(line), "\r"))
	if len(line) == 0 {
		return Candidate{}, false
	}
	var m map[string]json.RawMessage
	if err := json.Unmarshal(line, &m); err != nil {
		return Candidate{}, false
	}
	ev, ok := rawString(m, "event")
	if !ok || ev != "message" {
		return Candidate{}, false
	}
	timeF, ok := rawNumber(m, "time")
	if !ok || timeF <= 0 {
		return Candidate{}, false
	}
	msgTime := int64(timeF)

	prio := 3
	prioOK := true
	if _, exists := m["priority"]; exists {
		pf, ok := rawNumber(m, "priority")
		if !ok {
			prioOK = false
		} else {
			p := int(pf)
			if p < 1 {
				p = 1
			}
			if p > 5 {
				p = 5
			}
			prio = p
		}
	}

	title, hasTitle := rawString(m, "title")
	body, hasBody := rawString(m, "message")

	var meta map[string]json.RawMessage
	bodyIsJSON := false
	if hasBody {
		trimmed := strings.TrimLeft(body, " \t\r\n\v\f")
		if strings.HasPrefix(trimmed, "{") {
			if json.Unmarshal([]byte(trimmed), &meta) == nil && meta != nil {
				bodyIsJSON = true
			}
		}
	}

	useMeta := false
	priority := 3
	var expire int64
	text := ""

	if bodyIsJSON {
		if ver, ok := rawNumber(meta, "version"); ok && ver == 1.0 {
			ttlRaw, hasTTL := meta["ttl"]
			if !hasTTL {
				return Candidate{}, false
			}
			if ttlF, ttlIsNum := rawNumber(meta, "ttl"); ttlIsNum {
				_ = ttlRaw
				ttlS := int64(ttlF)
				if ttlF <= 0 || ttlS <= 0 || ttlS > MaxTTLS {
					return Candidate{}, false
				}
				msg, msgOK := rawString(meta, "msg")
				if !msgOK || msg == "" {
					if !(hasTitle && title != "") {
						return Candidate{}, false
					}
				} else {
					useMeta = true
					expire = msgTime + ttlS
					text = normalizeText(msg)
					if !prioOK {
						useMeta = false
					} else {
						priority = prio
					}
				}
			}
		}
	}

	if !useMeta {
		priority = 3
		expire = msgTime + FallbackTTLS
		if hasTitle && title != "" {
			text = normalizeText(title)
		} else if hasBody && !bodyIsJSON {
			text = normalizeText(body)
		} else {
			return Candidate{}, false
		}
	}
	if strings.TrimSpace(text) == "" {
		return Candidate{}, false
	}
	return Candidate{Priority: priority, Time: msgTime, Expire: expire, Text: text}, true
}

type UpdateFunc func(text string, expiresAt int64)

func buildStreamURL(cfg *config.Config, lastMsgTime int64) (string, error) {
	base := strings.TrimRight(cfg.NtfyURL, "/")
	if base == "" {
		base = "https://ntfy.sh"
	}
	u, err := url.Parse(base + "/" + url.PathEscape(cfg.NtfyTopic) + "/json")
	if err != nil {
		return "", err
	}
	q := u.Query()
	if lastMsgTime > 0 {
		q.Set("since", fmt.Sprintf("%d", lastMsgTime))
	} else {
		q.Set("since", "24h")
	}
	u.RawQuery = q.Encode()
	return u.String(), nil
}

func scanLines(ctx context.Context, r io.Reader, out chan<- []byte) error {
	sc := bufio.NewScanner(r)
	sc.Buffer(make([]byte, 8*1024), 256*1024)
	for sc.Scan() {
		line := append([]byte(nil), sc.Bytes()...)
		select {
		case out <- line:
		case <-ctx.Done():
			return ctx.Err()
		}
	}
	if err := sc.Err(); err != nil {
		return err
	}
	return io.EOF
}

// Run maintains the ntfy stream and calls onUpdate whenever the selected
// banner (text/expiry) changes. It reconnects until ctx is cancelled.
func Run(ctx context.Context, cfg *config.Config, onUpdate UpdateFunc) {
	if cfg.NtfyTopic == "" {
		return
	}
	client := &http.Client{
		Transport: &http.Transport{
			ResponseHeaderTimeout: 15 * time.Second,
			IdleConnTimeout:       90 * time.Second,
		},
	}
	var sel Selector
	var lastMsgTime int64
	var sentKnown bool
	var sentText string
	var sentExpire int64

	evaluate := func(now int64) {
		text, expire := "", int64(0)
		if best, ok := sel.Best(now); ok {
			text, expire = best.Text, best.Expire
		}
		changed := !sentKnown || text != sentText || expire != sentExpire
		if !sentKnown && text == "" {
			return
		}
		if changed {
			sentKnown = true
			sentText, sentExpire = text, expire
			onUpdate(text, expire)
		}
	}

	backoff := time.Second
	for ctx.Err() == nil {
		streamURL, err := buildStreamURL(cfg, lastMsgTime)
		if err != nil {
			log.Printf("ntfy url error: %v", err)
			return
		}
		req, err := http.NewRequestWithContext(ctx, http.MethodGet, streamURL, nil)
		if err != nil {
			log.Printf("ntfy request error: %v", err)
			return
		}
		if cfg.NtfyToken != "" {
			req.Header.Set("Authorization", "Bearer "+cfg.NtfyToken)
		}
		req.Header.Set("Accept", "application/x-ndjson")

		resp, err := client.Do(req)
		if err != nil {
			if ctx.Err() != nil {
				return
			}
			log.Printf("ntfy connect failed: %v", err)
			if !sleepCtx(ctx, backoff) {
				return
			}
			backoff = nextBackoff(backoff)
			continue
		}
		if resp.StatusCode != http.StatusOK {
			io.Copy(io.Discard, io.LimitReader(resp.Body, 1024))
			resp.Body.Close()
			log.Printf("ntfy stream HTTP %d", resp.StatusCode)
			if !sleepCtx(ctx, backoff) {
				return
			}
			backoff = nextBackoff(backoff)
			continue
		}
		backoff = time.Second
		log.Printf("ntfy stream connected")

		connCtx, cancel := context.WithCancel(ctx)
		lines := make(chan []byte, 16)
		errCh := make(chan error, 1)
		go func() {
			errCh <- scanLines(connCtx, resp.Body, lines)
		}()

		ticker := time.NewTicker(time.Second)
		lastActivity := time.Now()
		evaluate(time.Now().Unix())
		streaming := true
		for streaming {
			select {
			case <-ctx.Done():
				streaming = false
			case line, ok := <-lines:
				if !ok {
					streaming = false
					break
				}
				lastActivity = time.Now()
				if cand, ok := ParseMessageLine(line); ok {
					sel.Add(cand)
					if cand.Time > lastMsgTime {
						lastMsgTime = cand.Time
					}
					now := time.Now().Unix()
					bestBefore, _ := sel.Best(now)
					_ = bestBefore
					evaluate(now)
				}
			case <-ticker.C:
				if time.Since(lastActivity) > 90*time.Second {
					log.Printf("ntfy watchdog timeout, reconnecting")
					streaming = false
					break
				}
				evaluate(time.Now().Unix())
			}
		}
		ticker.Stop()
		cancel()
		resp.Body.Close()
		select {
		case err := <-errCh:
			if err != nil && err != io.EOF && ctx.Err() == nil {
				log.Printf("ntfy stream closed: %v", err)
			}
		default:
		}
		if ctx.Err() != nil {
			return
		}
		if !sleepCtx(ctx, backoff) {
			return
		}
		backoff = nextBackoff(backoff)
	}
}

func sleepCtx(ctx context.Context, d time.Duration) bool {
	t := time.NewTimer(d)
	defer t.Stop()
	select {
	case <-ctx.Done():
		return false
	case <-t.C:
		return true
	}
}

func nextBackoff(d time.Duration) time.Duration {
	d *= 2
	if d > 30*time.Second {
		return 30 * time.Second
	}
	return d
}
