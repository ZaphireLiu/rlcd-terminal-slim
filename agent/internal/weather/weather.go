// Package weather fetches Open-Meteo current-day forecast and formats it
// like the firmware: "阴 23°/15°".
package weather

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"math"
	"net/http"
	"time"
)

func ConditionName(code int) string {
	switch code {
	case 0:
		return "晴"
	case 1:
		return "少云"
	case 2:
		return "多云"
	case 3:
		return "阴"
	case 45, 48:
		return "雾"
	case 51, 53, 55, 61, 80:
		return "小雨"
	case 56, 57, 66, 67:
		return "冻雨"
	case 63:
		return "中雨"
	case 65:
		return "大雨"
	case 71, 73, 85:
		return "小雪"
	case 75:
		return "大雪"
	case 77:
		return "雪"
	case 81:
		return "阵雨"
	case 82:
		return "暴雨"
	case 86:
		return "阵雪"
	case 95, 96, 99:
		return "雷阵雨"
	default:
		return "未知"
	}
}

type response struct {
	Daily struct {
		WeatherCode []int     `json:"weather_code"`
		TempMax     []float64 `json:"temperature_2m_max"`
		TempMin     []float64 `json:"temperature_2m_min"`
	} `json:"daily"`
}

func Parse(data []byte) (string, error) {
	var r response
	if err := json.Unmarshal(data, &r); err != nil {
		return "", err
	}
	d := r.Daily
	if len(d.WeatherCode) == 0 || len(d.TempMax) == 0 || len(d.TempMin) == 0 {
		return "", fmt.Errorf("weather fields missing")
	}
	hi := int(math.Round(d.TempMax[0]))
	lo := int(math.Round(d.TempMin[0]))
	return fmt.Sprintf("%s %d°/%d°", ConditionName(d.WeatherCode[0]), hi, lo), nil
}

func Fetch(ctx context.Context, lat, lon float64, client *http.Client) (string, error) {
	url := fmt.Sprintf("https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&daily=weather_code,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=1", lat, lon)
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, url, nil)
	if err != nil {
		return "", err
	}
	req.Header.Set("Accept", "application/json")
	if client == nil {
		client = &http.Client{Timeout: 15 * time.Second}
	}
	resp, err := client.Do(req)
	if err != nil {
		return "", err
	}
	defer resp.Body.Close()
	body, err := io.ReadAll(io.LimitReader(resp.Body, 64*1024))
	if err != nil {
		return "", err
	}
	if resp.StatusCode != http.StatusOK {
		return "", fmt.Errorf("HTTP %d", resp.StatusCode)
	}
	return Parse(body)
}
