package vikunja

import (
	"context"
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"rlcd-agent/internal/config"
)

func TestFilters(t *testing.T) {
	if got := BuildFilter("due_date > 1970-01-02", 3); got != "due_date > 1970-01-02 && done = false && project_id = 3" {
		t.Fatalf("filter = %q", got)
	}
	if got := BuildCountFilter(0); got != "done = false" {
		t.Fatalf("count filter = %q", got)
	}
}

func TestFetch(t *testing.T) {
	var sawAuth, sawFilter string
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		sawAuth = r.Header.Get("Authorization")
		sawFilter = r.URL.Query().Get("filter")
		if r.URL.Query().Get("per_page") == "1" {
			fmt.Fprint(w, `{"items":[],"total":12,"total_pages":12}`)
			return
		}
		if r.URL.Query().Get("page") == "1" {
			fmt.Fprint(w, `{"items":[{"id":1,"title":"A","due_date":"2026-12-15T20:30:00+08:00","done":false,"priority":2,"description":"ignored"}],"total":1,"total_pages":1}`)
			return
		}
		t.Fatalf("unexpected request %s", r.URL.String())
	}))
	defer srv.Close()

	cfg := &config.Config{VkURL: srv.URL, VkToken: "tk_x", VkFilter: "due_date > 1970-01-02", RefreshS: 600}
	res, err := Fetch(context.Background(), cfg, 3, nil)
	if err != nil {
		t.Fatalf("fetch: %v", err)
	}
	if sawAuth != "Bearer tk_x" {
		t.Fatalf("auth = %q", sawAuth)
	}
	if !strings.Contains(sawFilter, "project_id = 3") {
		t.Fatalf("filter = %q", sawFilter)
	}
	if res.Total != 1 || res.Undone == nil || *res.Undone != 12 || len(res.Items) != 1 {
		t.Fatalf("result = %+v", res)
	}
	b, _ := json.Marshal(res.Items[0])
	if strings.Contains(string(b), "description") {
		t.Fatalf("description should be stripped: %s", b)
	}
}
