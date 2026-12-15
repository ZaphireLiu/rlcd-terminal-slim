// Package vikunja fetches tasks for a project and the undone task count.
// It mirrors the firmware's query semantics but sends compact task objects
// that the board parses with its existing Vikunja parser.
package vikunja

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"net/url"
	"strings"
	"time"

	"rlcd-agent/internal/config"
)

const (
	PageSize = 50
	MaxPages = 6
	MaxItems = 200
)

type Item struct {
	Title     json.RawMessage `json:"title,omitempty"`
	DueDate   json.RawMessage `json:"due_date,omitempty"`
	Done      json.RawMessage `json:"done,omitempty"`
	Priority  json.RawMessage `json:"priority,omitempty"`
	ProjectID json.RawMessage `json:"project_id,omitempty"`
}

type Result struct {
	Items           []Item
	Total           int
	Undone          *int
	UndoneProjects  []uint32
	UndoneTruncated bool
	FetchedAt       int64
}

func projectCondition(projectIDs []uint32) string {
	ids := make([]uint32, 0, len(projectIDs))
	for _, id := range projectIDs {
		if id != 0 {
			ids = append(ids, id)
		}
	}
	switch len(ids) {
	case 0:
		return ""
	case 1:
		return fmt.Sprintf(" && project_id = %d", ids[0])
	default:
		parts := make([]string, len(ids))
		for i, id := range ids {
			parts[i] = fmt.Sprintf("project_id = %d", id)
		}
		return " && (" + strings.Join(parts, " || ") + ")"
	}
}

func BuildFilter(vkFilter string, projectIDs []uint32) string {
	return vkFilter + " && done = false" + projectCondition(projectIDs)
}

func BuildCountFilter(projectIDs []uint32) string {
	return "done = false" + projectCondition(projectIDs)
}

func encodeFilter(f string) string {
	return strings.ReplaceAll(url.QueryEscape(f), "+", "%20")
}

type pageEnvelope struct {
	Items      []Item `json:"items"`
	Total      int    `json:"total"`
	TotalPages int    `json:"total_pages"`
}

func parsePage(body []byte) (pageEnvelope, error) {
	trimmed := strings.TrimSpace(string(body))
	if strings.HasPrefix(trimmed, "[") {
		var items []Item
		if err := json.Unmarshal(body, &items); err != nil {
			return pageEnvelope{}, err
		}
		return pageEnvelope{Items: items, Total: len(items)}, nil
	}
	var p pageEnvelope
	if err := json.Unmarshal(body, &p); err != nil {
		return pageEnvelope{}, err
	}
	return p, nil
}

func doGET(ctx context.Context, client *http.Client, rawURL, token string) ([]byte, error) {
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, rawURL, nil)
	if err != nil {
		return nil, err
	}
	req.Header.Set("Authorization", "Bearer "+token)
	req.Header.Set("Accept", "application/json")
	resp, err := client.Do(req)
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	body, err := io.ReadAll(io.LimitReader(resp.Body, 2*1024*1024))
	if err != nil {
		return nil, err
	}
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("HTTP %d", resp.StatusCode)
	}
	return body, nil
}

type undonePageEnvelope struct {
	Items []struct {
		ProjectID uint32 `json:"project_id"`
	} `json:"items"`
	Total      int `json:"total"`
	TotalPages int `json:"total_pages"`
}

func fetchUndoneProjects(ctx context.Context, client *http.Client, base, token string) ([]uint32, *int, bool, error) {
	filter := encodeFilter("done = false")
	ids := []uint32{}
	total := -1
	totalPages := 0
	truncated := false
	for page := 1; page <= MaxPages; page++ {
		rawURL := fmt.Sprintf("%s/api/v2/tasks?per_page=%d&page=%d&filter=%s",
			base, PageSize, page, filter)
		body, err := doGET(ctx, client, rawURL, token)
		if err != nil {
			return nil, nil, false, err
		}
		trimmed := strings.TrimSpace(string(body))
		var items []struct {
			ProjectID uint32 `json:"project_id"`
		}
		if strings.HasPrefix(trimmed, "[") {
			if err := json.Unmarshal(body, &items); err != nil {
				return nil, nil, false, err
			}
			if total < 0 {
				total = len(items)
			}
		} else {
			var p undonePageEnvelope
			if err := json.Unmarshal(body, &p); err != nil {
				return nil, nil, false, err
			}
			if page == 1 {
				total = p.Total
				totalPages = p.TotalPages
			}
			items = p.Items
		}
		for _, it := range items {
			if it.ProjectID == 0 {
				continue
			}
			if len(ids) < MaxItems {
				ids = append(ids, it.ProjectID)
			} else {
				truncated = true
			}
		}
		if totalPages > 0 {
			if page >= totalPages {
				break
			}
		} else if len(items) < PageSize {
			break
		}
		if page == MaxPages {
			truncated = true
		}
	}
	if total >= 0 && total > len(ids) {
		truncated = true
	}
	var totalPtr *int
	if total >= 0 {
		n := total
		totalPtr = &n
	}
	return ids, totalPtr, truncated, nil
}

// Fetch pulls tasks for projectIDs (empty = no project filter) and the undone count.
func Fetch(ctx context.Context, cfg *config.Config, projectIDs []uint32, client *http.Client) (Result, error) {
	if client == nil {
		client = &http.Client{Timeout: 25 * time.Second}
	}
	base := strings.TrimRight(cfg.VkURL, "/")
	filter := encodeFilter(BuildFilter(cfg.VkFilter, projectIDs))
	res := Result{Items: []Item{}, UndoneProjects: []uint32{}}
	totalPages := 0
	for page := 1; page <= MaxPages; page++ {
		rawURL := fmt.Sprintf("%s/api/v2/tasks?per_page=%d&page=%d&sort_by=due_date&order_by=asc&filter=%s",
			base, PageSize, page, filter)
		body, err := doGET(ctx, client, rawURL, cfg.VkToken)
		if err != nil {
			return Result{}, err
		}
		p, err := parsePage(body)
		if err != nil {
			return Result{}, fmt.Errorf("JSON 解析失败 (page %d)", page)
		}
		if page == 1 {
			res.Total = p.Total
			totalPages = p.TotalPages
		}
		for _, it := range p.Items {
			if len(res.Items) >= MaxItems {
				break
			}
			res.Items = append(res.Items, it)
		}
		if len(res.Items) >= MaxItems {
			break
		}
		if totalPages > 0 {
			if page >= totalPages {
				break
			}
		} else if len(p.Items) < PageSize {
			break
		}
	}

	undoneIDs, undoneTotal, undoneTruncated, err :=
		fetchUndoneProjects(ctx, client, base, cfg.VkToken)
	if err != nil {
		log.Printf("undone tasks failed: %v", err)
	} else {
		res.UndoneProjects = undoneIDs
		res.Undone = undoneTotal
		res.UndoneTruncated = undoneTruncated
	}
	res.FetchedAt = time.Now().Unix()
	return res, nil
}
