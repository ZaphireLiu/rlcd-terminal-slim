package proto

import (
	"bytes"
	"strings"
	"testing"
)

func TestRoundTrip(t *testing.T) {
	payload := []byte(`{"type":"sub","project_id":3,"gen":1}`)
	frame, err := Encode(payload)
	if err != nil {
		t.Fatalf("encode: %v", err)
	}
	if frame[0] != STX || frame[len(frame)-1] != '\n' {
		t.Fatalf("bad frame delimiters")
	}
	var got [][]byte
	var logs []string
	p := NewParser(func(b []byte) { got = append(got, append([]byte(nil), b...)) },
		func(s string) { logs = append(logs, s) })
	// feed one byte at a time
	for i := range frame {
		p.Feed(frame[i : i+1])
	}
	if len(got) != 1 || string(got[0]) != string(payload) {
		t.Fatalf("decoded %q", got)
	}
	if len(logs) != 0 {
		t.Fatalf("unexpected logs: %v", logs)
	}
}

func TestInterleavedLogsAndFrames(t *testing.T) {
	f1, _ := Encode([]byte(`{"type":"ping","ts":1}`))
	f2, _ := Encode([]byte(`{"type":"sys","weather":"阴 -1°/-6°"}`))
	stream := append([]byte("I (1) app: hi\r\n"), f1...)
	stream = append(stream, []byte("partial log\n")...)
	stream = append(stream, f2...)

	var got [][]byte
	var logs []string
	p := NewParser(func(b []byte) { got = append(got, append([]byte(nil), b...)) },
		func(s string) { logs = append(logs, s) })
	p.Feed(stream)
	p.FlushLog()
	if len(got) != 2 {
		t.Fatalf("got %d frames, want 2", len(got))
	}
	if string(got[1]) != `{"type":"sys","weather":"阴 -1°/-6°"}` {
		t.Fatalf("second frame %q", got[1])
	}
	if len(logs) != 2 || logs[0] != "I (1) app: hi" || logs[1] != "partial log" {
		t.Fatalf("logs = %q", logs)
	}
}

func TestBadFrameRecovers(t *testing.T) {
	stream := []byte("\x0299999\x03x\n")
	ok, _ := Encode([]byte(`{}`))
	stream = append(stream, ok...)
	var got [][]byte
	p := NewParser(func(b []byte) { got = append(got, b) }, nil)
	p.Feed(stream)
	if len(got) != 1 || string(got[0]) != "{}" {
		t.Fatalf("got %q", got)
	}
	if _, err := Encode(bytes.Repeat([]byte("a"), MaxPayload+1)); err == nil {
		t.Fatalf("oversized payload accepted")
	}
	if _, err := Encode(nil); err == nil {
		t.Fatalf("empty payload accepted")
	}
	if !strings.Contains(string(ok), "\x02"+"2"+"\x03") {
		t.Fatalf("unexpected encoding %q", ok)
	}
}
