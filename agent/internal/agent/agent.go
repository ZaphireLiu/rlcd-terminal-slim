// Package agent orchestrates the PC-side agent: serial protocol, heartbeat,
// Vikunja task requests, ntfy long stream, and weather updates.
package agent

import (
	"context"
	"encoding/json"
	"log"
	"regexp"
	"sync"
	"time"

	"rlcd-agent/internal/config"
	"rlcd-agent/internal/ntfy"
	"rlcd-agent/internal/seriallink"
	"rlcd-agent/internal/vikunja"
	"rlcd-agent/internal/weather"
)

const AgentVersion = "rlcd-agent/0.1"

type helloMsg struct {
	Type  string `json:"type"`
	TS    int64  `json:"ts"`
	Agent string `json:"agent"`
}

type pingMsg struct {
	Type string `json:"type"`
	TS   int64  `json:"ts"`
}

type sysMsg struct {
	Type    string `json:"type"`
	Weather string `json:"weather"`
}

type notifyMsg struct {
	Type      string `json:"type"`
	Text      string `json:"text"`
	ExpiresAt int64  `json:"expires_at"`
}

type tasksMsg struct {
	Type            string         `json:"type"`
	IDs             []uint32       `json:"ids,omitempty"`
	Gen             uint32         `json:"gen"`
	FetchedAt       int64          `json:"fetched_at"`
	Total           int            `json:"total"`
	TotalUndone     *int           `json:"total_undone,omitempty"`
	UndoneProjects  []uint32       `json:"undone_projects,omitempty"`
	UndoneTruncated bool           `json:"undone_truncated,omitempty"`
	Error           string         `json:"error,omitempty"`
	Items           []vikunja.Item `json:"items"`
}

type inboundEnvelope struct {
	Type      string    `json:"type"`
	IDs       *[]uint32 `json:"ids"`
	ProjectID *uint32   `json:"project_id"`
	Gen       uint32    `json:"gen"`
}

func (e *inboundEnvelope) projectIDs() []uint32 {
	if e.IDs != nil {
		return *e.IDs
	}
	if e.ProjectID != nil && *e.ProjectID != 0 {
		return []uint32{*e.ProjectID}
	}
	return nil
}

type Agent struct {
	cfg  *config.Config
	link *seriallink.Link
}

var ansiRE = regexp.MustCompile(`\x1b\[[0-9;]*m`)

func New(cfg *config.Config, link *seriallink.Link) *Agent {
	return &Agent{cfg: cfg, link: link}
}

type state struct {
	mu            sync.Mutex
	weather       string
	weatherKnown  bool
	notifyText    string
	notifyExpires int64
	notifyKnown   bool
	taskCancel    context.CancelFunc
}

func (a *Agent) sendJSON(v any) error {
	return a.link.SendJSON(v)
}

func (a *Agent) sendHello() {
	ts := time.Now().Unix()
	if err := a.sendJSON(helloMsg{Type: "hello", TS: ts, Agent: AgentVersion}); err != nil {
		return
	}
	log.Printf("hello sent (ts=%d)", ts)
}

func (a *Agent) sendPing() {
	_ = a.sendJSON(pingMsg{Type: "ping", TS: time.Now().Unix()})
}

func (a *Agent) resendState(st *state) {
	st.mu.Lock()
	wk, w := st.weatherKnown, st.weather
	nk, nt, ne := st.notifyKnown, st.notifyText, st.notifyExpires
	st.mu.Unlock()
	if wk {
		_ = a.sendJSON(sysMsg{Type: "sys", Weather: w})
	}
	if nk {
		_ = a.sendJSON(notifyMsg{Type: "notify", Text: nt, ExpiresAt: ne})
	}
}

func (a *Agent) onConnect(st *state) {
	log.Printf("board serial connected")
	a.sendHello()
	a.sendPing()
	a.resendState(st)
}

func (a *Agent) onLog(line string) {
	clean := ansiRE.ReplaceAllString(line, "")
	log.Printf("[LOG] %s", clean)
}

func (a *Agent) startTasks(ctx context.Context, st *state, gen uint32) {
	st.mu.Lock()
	if st.taskCancel != nil {
		st.taskCancel()
	}
	tctx, cancel := context.WithCancel(ctx)
	st.taskCancel = cancel
	st.mu.Unlock()

	go func() {
		start := time.Now()
		res, err := vikunja.Fetch(tctx, a.cfg, nil, nil)
		if tctx.Err() != nil {
			return
		}
		msg := tasksMsg{
			Type:            "tasks",
			Gen:             gen,
			FetchedAt:       time.Now().Unix(),
			Total:           0,
			UndoneProjects:  []uint32{},
			UndoneTruncated: false,
			Items:           []vikunja.Item{},
		}
		if err != nil {
			msg.Error = err.Error()
			msg.FetchedAt = time.Now().Unix()
			log.Printf("tasks all gen=%d failed (%v): %v",
				gen, time.Since(start).Round(time.Millisecond), err)
		} else {
			msg.FetchedAt = res.FetchedAt
			msg.Total = res.Total
			msg.TotalUndone = res.Undone
			msg.UndoneProjects = res.UndoneProjects
			msg.UndoneTruncated = res.UndoneTruncated
			msg.Items = res.Items
			undone := -1
			if res.Undone != nil {
				undone = *res.Undone
			}
			log.Printf("tasks all gen=%d: %d items, total=%d undone=%d (%v)",
				gen, len(res.Items), res.Total, undone,
				time.Since(start).Round(time.Millisecond))
		}
		if err := a.link.SendJSON(msg); err != nil {
			log.Printf("send tasks failed: %v", err)
		}
	}()
}

func (a *Agent) onFrame(ctx context.Context, st *state, payload []byte) {
	var env inboundEnvelope
	if err := json.Unmarshal(payload, &env); err != nil {
		log.Printf("invalid frame JSON: %v", err)
		return
	}
	switch env.Type {
	case "ready":
		log.Printf("board ready")
		a.sendHello()
		a.sendPing()
		a.resendState(st)
	case "sub":
		log.Printf("sub gen=%d", env.Gen)
		a.resendState(st)
		a.startTasks(ctx, st, env.Gen)
	case "pong":
		// board liveness; no action
	default:
		_ = env
	}
}

func (a *Agent) setWeather(st *state, text string) {
	st.mu.Lock()
	prev, known := st.weather, st.weatherKnown
	st.weather, st.weatherKnown = text, true
	st.mu.Unlock()
	if !known || prev != text {
		log.Printf("weather: %s", text)
		if err := a.sendJSON(sysMsg{Type: "sys", Weather: text}); err != nil {
			log.Printf("send weather failed: %v", err)
		}
	}
}

func (a *Agent) weatherLoop(ctx context.Context, st *state) {
	if !a.cfg.WeatherEnabled() {
		return
	}
	for ctx.Err() == nil {
		text, err := weather.Fetch(ctx, *a.cfg.WeatherLat, *a.cfg.WeatherLon, nil)
		wait := 30 * time.Minute
		if err != nil {
			if ctx.Err() != nil {
				return
			}
			log.Printf("weather failed: %v", err)
			wait = 5 * time.Minute
		} else {
			a.setWeather(st, text)
		}
		if !sleepCtx(ctx, wait) {
			return
		}
	}
}

func (a *Agent) setNotify(st *state, text string, expires int64) {
	st.mu.Lock()
	st.notifyText, st.notifyExpires, st.notifyKnown = text, expires, true
	st.mu.Unlock()
	if text == "" {
		log.Printf("notify cleared")
	} else {
		log.Printf("notify: %q (expires=%d)", text, expires)
	}
	if err := a.sendJSON(notifyMsg{Type: "notify", Text: text, ExpiresAt: expires}); err != nil {
		log.Printf("send notify failed: %v", err)
	}
}

func (a *Agent) heartbeatLoop(ctx context.Context) {
	t := time.NewTicker(10 * time.Second)
	defer t.Stop()
	for {
		select {
		case <-ctx.Done():
			return
		case <-t.C:
			a.sendPing()
		}
	}
}

// Run blocks until ctx is cancelled.
func (a *Agent) Run(ctx context.Context, port string) {
	if !a.cfg.WeatherEnabled() {
		log.Printf("weather disabled")
	}
	if a.cfg.NtfyTopic == "" {
		log.Printf("ntfy disabled")
	}
	var st state
	var wg sync.WaitGroup

	wg.Add(1)
	go func() {
		defer wg.Done()
		a.heartbeatLoop(ctx)
	}()

	if a.cfg.NtfyTopic != "" {
		wg.Add(1)
		go func() {
			defer wg.Done()
			ntfy.Run(ctx, a.cfg, func(text string, expires int64) {
				a.setNotify(&st, text, expires)
			})
		}()
	}
	if a.cfg.WeatherEnabled() {
		wg.Add(1)
		go func() {
			defer wg.Done()
			a.weatherLoop(ctx, &st)
		}()
	}

	handlers := seriallink.Handlers{
		OnConnect: func() { a.onConnect(&st) },
		OnFrame: func(payload []byte) {
			a.onFrame(ctx, &st, payload)
		},
		OnLog: a.onLog,
	}
	a.link.Run(ctx, port, handlers)

	st.mu.Lock()
	if st.taskCancel != nil {
		st.taskCancel()
	}
	st.mu.Unlock()
	wg.Wait()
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
