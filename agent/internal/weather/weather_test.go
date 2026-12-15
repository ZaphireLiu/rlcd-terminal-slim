package weather

import "testing"

func TestParse(t *testing.T) {
	body := []byte(`{"daily":{"weather_code":[3],"temperature_2m_max":[23.4],"temperature_2m_min":[15.2]}}`)
	got, err := Parse(body)
	if err != nil || got != "阴 23°/15°" {
		t.Fatalf("got %q err %v", got, err)
	}
	neg := []byte(`{"daily":{"weather_code":[71],"temperature_2m_max":[-3.2],"temperature_2m_min":[-8.4]}}`)
	got, err = Parse(neg)
	if err != nil || got != "小雪 -3°/-8°" {
		t.Fatalf("got %q err %v", got, err)
	}
	if _, err := Parse([]byte(`{"daily":{}}`)); err == nil {
		t.Fatalf("missing fields should fail")
	}
}
