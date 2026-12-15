// Package config loads the provisioning JSON format, ignoring WiFi fields.
package config

import (
	"encoding/json"
	"fmt"
	"os"
)

type Config struct {
	Version  int    `json:"version"`
	VkURL    string `json:"vk_url"`
	VkToken  string `json:"vk_token"`
	VkFilter string `json:"vk_filter"`
	RefreshS int    `json:"refresh_s"`

	NtfyURL   string `json:"ntfy_url"`
	NtfyTopic string `json:"ntfy_topic"`
	NtfyToken string `json:"ntfy_token"`

	InfoBox    int      `json:"info_box"`
	WeatherLat *float64 `json:"weather_lat"`
	WeatherLon *float64 `json:"weather_lon"`
}

func (c *Config) WeatherEnabled() bool {
	return c.InfoBox == 1 && c.WeatherLat != nil && c.WeatherLon != nil
}

func Parse(data []byte) (*Config, error) {
	var c Config
	if err := json.Unmarshal(data, &c); err != nil {
		return nil, fmt.Errorf("JSON 解析失败: %w", err)
	}
	if c.Version != 1 {
		return nil, fmt.Errorf("version 必须为 1")
	}
	if c.VkURL == "" || c.VkToken == "" {
		return nil, fmt.Errorf("vk_url 和 vk_token 不能为空")
	}
	if c.VkFilter == "" {
		c.VkFilter = "due_date > 1970-01-02"
	}
	if c.RefreshS == 0 {
		c.RefreshS = 600
	}
	if c.RefreshS < 30 || c.RefreshS > 3600 {
		return nil, fmt.Errorf("refresh_s 超出范围（30–3600）")
	}
	if c.InfoBox != 0 && c.InfoBox != 1 {
		return nil, fmt.Errorf("info_box 只能是 0 或 1")
	}
	if (c.WeatherLat == nil) != (c.WeatherLon == nil) {
		return nil, fmt.Errorf("weather_lat 和 weather_lon 必须同时提供")
	}
	if c.InfoBox == 1 && c.WeatherLat == nil {
		return nil, fmt.Errorf("info_box=1 需要同时配置 weather_lat 和 weather_lon")
	}
	if c.WeatherLat != nil {
		if *c.WeatherLat < -90 || *c.WeatherLat > 90 {
			return nil, fmt.Errorf("weather_lat 超出范围")
		}
		if *c.WeatherLon < -180 || *c.WeatherLon > 180 {
			return nil, fmt.Errorf("weather_lon 超出范围")
		}
	}
	return &c, nil
}

func Load(path string) (*Config, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	return Parse(data)
}
