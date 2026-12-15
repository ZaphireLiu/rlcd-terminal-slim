// Package proto implements the framed JSON protocol shared with the firmware.
//
// Frame format: 0x02 <ASCII decimal payload length> 0x03 <payload> '\n'
// Non-frame bytes on the board->PC direction are raw firmware logs.
package proto

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"sync"
)

const (
	STX        = 0x02
	ETX        = 0x03
	MaxPayload = 65536
)

var (
	ErrTooLarge = errors.New("payload too large or empty")
	ErrBadFrame = errors.New("bad frame")
)

// Encode builds a wire frame from a JSON payload.
func Encode(payload []byte) ([]byte, error) {
	if len(payload) == 0 || len(payload) > MaxPayload {
		return nil, ErrTooLarge
	}
	hdr := fmt.Sprintf("\x02%d\x03", len(payload))
	out := make([]byte, 0, len(hdr)+len(payload)+1)
	out = append(out, hdr...)
	out = append(out, payload...)
	out = append(out, '\n')
	return out, nil
}

// MarshalJSON marshals v without HTML escaping and without a trailing newline.
func MarshalJSON(v any) ([]byte, error) {
	var buf bytes.Buffer
	enc := json.NewEncoder(&buf)
	enc.SetEscapeHTML(false)
	if err := enc.Encode(v); err != nil {
		return nil, err
	}
	b := buf.Bytes()
	if len(b) > 0 && b[len(b)-1] == '\n' {
		b = b[:len(b)-1]
	}
	return b, nil
}

// Writer serializes framed writes to one connection.
type Writer struct {
	mu sync.Mutex
	w  io.Writer
}

func NewWriter(w io.Writer) *Writer {
	return &Writer{w: w}
}

func (w *Writer) SetWriter(dst io.Writer) {
	w.mu.Lock()
	w.w = dst
	w.mu.Unlock()
}

func (w *Writer) Send(payload []byte) error {
	frame, err := Encode(payload)
	if err != nil {
		return err
	}
	w.mu.Lock()
	defer w.mu.Unlock()
	if w.w == nil {
		return errors.New("not connected")
	}
	_, err = w.w.Write(frame)
	return err
}

func (w *Writer) SendJSON(v any) error {
	b, err := MarshalJSON(v)
	if err != nil {
		return err
	}
	return w.Send(b)
}

// Parser is a streaming frame decoder tolerant to interleaved raw log text.
type Parser struct {
	onFrame func([]byte)
	onLog   func(string)

	state    int
	digits   []byte
	expect   int
	got      int
	frame    []byte
	logLine  []byte
	maxLogSz int
}

const (
	stSeek = iota
	stLen
	stPayload
	stEnd
)

func NewParser(onFrame func([]byte), onLog func(string)) *Parser {
	return &Parser{onFrame: onFrame, onLog: onLog, maxLogSz: 64 * 1024}
}

func (p *Parser) flushLog() {
	if len(p.logLine) == 0 {
		return
	}
	if p.onLog != nil {
		line := string(p.logLine)
		p.onLog(line)
	}
	p.logLine = p.logLine[:0]
}

// Feed consumes stream bytes; frames are delivered to onFrame, other lines to onLog.
func (p *Parser) Feed(data []byte) {
	for _, c := range data {
		switch p.state {
		case stSeek:
			if c == STX {
				p.flushLog()
				p.state = stLen
				p.digits = p.digits[:0]
				p.expect = 0
				p.got = 0
				continue
			}
			if c == '\n' {
				p.flushLog()
			} else if c != '\r' {
				if len(p.logLine) < p.maxLogSz {
					p.logLine = append(p.logLine, c)
				}
			}

		case stLen:
			if c >= '0' && c <= '9' {
				if len(p.digits) >= 6 {
					p.state = stSeek
					continue
				}
				p.digits = append(p.digits, c)
				p.expect = p.expect*10 + int(c-'0')
				continue
			}
			if c == ETX && len(p.digits) > 0 && p.expect > 0 && p.expect <= MaxPayload {
				p.frame = make([]byte, p.expect)
				p.got = 0
				p.state = stPayload
			} else {
				p.state = stSeek
			}

		case stPayload:
			p.frame[p.got] = c
			p.got++
			if p.got == p.expect {
				p.state = stEnd
			}

		case stEnd:
			if c == '\n' {
				if p.onFrame != nil {
					p.onFrame(p.frame)
				}
				p.state = stSeek
			} else if c == '\r' {
				// tolerate CRLF
			} else if c == STX {
				p.digits = p.digits[:0]
				p.expect = 0
				p.got = 0
				p.state = stLen
			} else {
				p.state = stSeek
			}
		}
	}
}

// FlushLog emits any partial log line (e.g. before disconnect).
func (p *Parser) FlushLog() {
	p.flushLog()
}
