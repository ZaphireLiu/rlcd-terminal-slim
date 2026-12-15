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
	if got := BuildFilter("due_date > 1970-01-02", []uint32{3}); got != "due_date > 1970-01-02 && done = false && project_id = 3" {
		t.Fatalf("filter = %q", got)
	}
	if got := BuildFilter("due_date > 1970-01-02", nil); got != "due_date > 1970-01-02 && done = false" {
		t.Fatalf("all-projects filter = %q", got)
	}
	if got := BuildFilter("due_date > 1970-01-02", []uint32{3, 10, 11}); got != "due_date > 1970-01-02 && done = false && (project_id = 3 || project_id = 10 || project_id = 11)" {
		t.Fatalf("multi-project filter = %q", got)
	}
	if got := BuildCountFilter(nil); got != "done = false" {
		t.Fatalf("count filter = %q", got)
	}
	if got := BuildCountFilter([]uint32{3, 10}); got != "done = false && (project_id = 3 || project_id = 10)" {
		t.Fatalf("multi count filter = %q", got)
	}
}

func TestFetch(t *testing.T) {
	var sawAuth, sawDueFilter, sawUndoneFilter string
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		sawAuth = r.Header.Get("Authorization")
		filter := r.URL.Query().Get("filter")
		if filter == "done = false" {
			sawUndoneFilter = filter
			fmt.Fprint(w, `{"items":[{"id":2,"project_id":3},{"id":3,"project_id":4}],"total":2,"total_pages":1}`)
			return
		}
		sawDueFilter = filter
		if r.URL.Query().Get("page") == "1" {
			fmt.Fprint(w, `{"items":[{"id":1,"title":"A","due_date":"2026-12-15T20:30:00+08:00","done":false,"priority":2,"project_id":3,"description":"ignored"}],"total":1,"total_pages":1}`)
			return
		}
		t.Fatalf("unexpected request %s", r.URL.String())
	}))
	defer srv.Close()

	cfg := &config.Config{VkURL: srv.URL, VkToken: "tk_x", VkFilter: "due_date > 1970-01-02", RefreshS: 600}
	res, err := Fetch(context.Background(), cfg, nil, nil)
	if err != nil {
		t.Fatalf("fetch: %v", err)
	}
	if sawAuth != "Bearer tk_x" {
		t.Fatalf("auth = %q", sawAuth)
	}
	if sawDueFilter != "due_date > 1970-01-02 && done = false" {
		t.Fatalf("due filter = %q", sawDueFilter)
	}
	if sawUndoneFilter != "done = false" {
		t.Fatalf("undone filter = %q", sawUndoneFilter)
	}
	if res.Total != 1 || res.Undone == nil || *res.Undone != 2 || len(res.Items) != 1 {
		t.Fatalf("result = %+v", res)
	}
	if res.UndoneTruncated || len(res.UndoneProjects) != 2 || res.UndoneProjects[0] != 3 || res.UndoneProjects[1] != 4 {
		t.Fatalf("undone projects = %v truncated=%v", res.UndoneProjects, res.UndoneTruncated)
	}
	b, _ := json.Marshal(res.Items[0])
	if strings.Contains(string(b), "description") {
		t.Fatalf("description should be stripped: %s", b)
	}
	if !strings.Contains(string(b), `"project_id":3`) {
		t.Fatalf("project_id should be kept: %s", b)
	}
}
