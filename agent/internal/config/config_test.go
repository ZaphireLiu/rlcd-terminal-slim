package config

import (
	"fmt"
	"testing"
)

func TestParseIgnoresWiFi(t *testing.T) {
	data := []byte(`{"version":1,"wifi_ssid":"x","wifi_pass":"secret",
		"link":"usb","vk_url":"https://vikunja.example.com","vk_token":"tk_test",
		"vk_filter":"due_date > 1970-01-02","refresh_s":600,
		"projects":[{"id":3,"name":"工作"}],"info_box":1,
		"weather_lat":39.9,"weather_lon":116.4,
		"ntfy_url":"https://ntfy.example.com","ntfy_topic":"t","ntfy_token":"tk_n"}`)
	c, err := Parse(data)
	if err != nil {
		t.Fatalf("parse: %v", err)
	}
	if !c.WeatherEnabled() || *c.WeatherLat != 39.9 || *c.WeatherLon != 116.4 {
		t.Fatalf("weather config not parsed: %+v", c)
	}
	if c.RefreshS != 600 || c.VkFilter != "due_date > 1970-01-02" {
		t.Fatalf("unexpected values: %+v", c)
	}
}

func TestParseValidation(t *testing.T) {
	base := `{"version":1,"vk_url":"u","vk_token":"t"%s}`
	if _, err := Parse([]byte(fmt.Sprintf(base, ""))); err != nil {
		t.Fatalf("minimal config should pass: %v", err)
	}
	if _, err := Parse([]byte(fmt.Sprintf(base, `,"info_box":1`))); err == nil {
		t.Fatalf("info_box=1 without coords should fail")
	}
	if _, err := Parse([]byte(fmt.Sprintf(base, `,"info_box":1,"weather_lat":0,"weather_lon":0`))); err != nil {
		t.Fatalf("real (0,0) coords should pass: %v", err)
	}
	if _, err := Parse([]byte(fmt.Sprintf(base, `,"info_box":1,"weather_lat":"39.9","weather_lon":116.4`))); err == nil {
		t.Fatalf("string coords should fail")
	}
	if _, err := Parse([]byte(`{"version":2,"vk_url":"u","vk_token":"t"}`)); err == nil {
		t.Fatalf("bad version should fail")
	}
}
