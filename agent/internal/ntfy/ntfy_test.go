package ntfy

import (
	"testing"
)

func TestParseMetadata(t *testing.T) {
	line := []byte(`{"event":"message","time":1000,"priority":4,"title":"T","message":"{\"version\":1,\"ttl\":300,\"msg\":\"构建完成\"}"}`)
	c, ok := ParseMessageLine(line)
	if !ok {
		t.Fatalf("metadata message rejected")
	}
	if c.Priority != 4 || c.Expire != 1300 || c.Text != "构建完成" {
		t.Fatalf("candidate = %+v", c)
	}

	// ttl missing -> reject
	if _, ok := ParseMessageLine([]byte(`{"event":"message","time":1000,"message":"{\"version\":1,\"msg\":\"x\"}"}`)); ok {
		t.Fatalf("missing ttl should reject")
	}
	// ttl invalid -> reject
	if _, ok := ParseMessageLine([]byte(`{"event":"message","time":1000,"message":"{\"version\":1,\"ttl\":0,\"msg\":\"x\"}"}`)); ok {
		t.Fatalf("invalid ttl should reject")
	}
	// fallback title
	c, ok = ParseMessageLine([]byte(`{"event":"message","time":1000,"priority":5,"title":"普通标题","message":"plain"}`))
	if !ok || c.Priority != 3 || c.Expire != 1450 || c.Text != "普通标题" {
		t.Fatalf("fallback = %+v ok=%v", c, ok)
	}
	// fallback non-JSON body
	c, ok = ParseMessageLine([]byte(`{"event":"message","time":1000,"message":"正文\n第二行"}`))
	if !ok || c.Text != "正文 第二行" {
		t.Fatalf("body fallback = %+v ok=%v", c, ok)
	}
	// JSON body without title -> reject
	if _, ok := ParseMessageLine([]byte(`{"event":"message","time":1000,"message":"{\"version\":1,\"ttl\":0,\"msg\":\"x\"}"}`)); ok {
		t.Fatalf("unusable JSON body should reject")
	}
	// non-message event
	if _, ok := ParseMessageLine([]byte(`{"event":"keepalive"}`)); ok {
		t.Fatalf("keepalive accepted")
	}
}

func TestSelector(t *testing.T) {
	var s Selector
	s.Add(Candidate{Priority: 3, Time: 100, Expire: 1000, Text: "low"})
	s.Add(Candidate{Priority: 4, Time: 90, Expire: 1000, Text: "high"})
	s.Add(Candidate{Priority: 4, Time: 120, Expire: 1000, Text: "high2"})
	best, ok := s.Best(500)
	if !ok || best.Text != "high2" {
		t.Fatalf("best = %+v", best)
	}
	// expire high2: its expire is 1000; prune with now > 1000 leaves nothing
	if _, ok := s.Best(1001); ok {
		t.Fatalf("expired candidates not pruned")
	}
}
