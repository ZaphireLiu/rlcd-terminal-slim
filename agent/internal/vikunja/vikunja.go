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
	Title    json.RawMessage `json:"title,omitempty"`
	DueDate  json.RawMessage `json:"due_date,omitempty"`
	Done     json.RawMessage `json:"done,omitempty"`
	Priority json.RawMessage `json:"priority,omitempty"`
}

type Result struct {
	Items     []Item
	Total     int
	Undone    *int
	FetchedAt int64
}

func BuildFilter(vkFilter string, projectID uint32) string {
	f := vkFilter + " && done = false"
	if projectID != 0 {
		f += fmt.Sprintf(" && project_id = %d", projectID)
	}
	return f
}

func BuildCountFilter(projectID uint32) string {
	f := "done = false"
	if projectID != 0 {
		f += fmt.Sprintf(" && project_id = %d", projectID)
	}
	return f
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

// Fetch pulls tasks for projectID (0 = no project filter) and the undone count.
func Fetch(ctx context.Context, cfg *config.Config, projectID uint32, client *http.Client) (Result, error) {
	if client == nil {
		client = &http.Client{Timeout: 25 * time.Second}
	}
	base := strings.TrimRight(cfg.VkURL, "/")
	filter := encodeFilter(BuildFilter(cfg.VkFilter, projectID))
	res := Result{Items: []Item{}}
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

	countURL := fmt.Sprintf("%s/api/v2/tasks?per_page=1&page=1&filter=%s",
		base, encodeFilter(BuildCountFilter(projectID)))
	if body, err := doGET(ctx, client, countURL, cfg.VkToken); err == nil {
		var v struct {
			Total *int `json:"total"`
		}
		if json.Unmarshal(body, &v) == nil && v.Total != nil {
			n := *v.Total
			res.Undone = &n
		}
	} else {
		log.Printf("undone count failed: %v", err)
	}
	res.FetchedAt = time.Now().Unix()
	return res, nil
}
