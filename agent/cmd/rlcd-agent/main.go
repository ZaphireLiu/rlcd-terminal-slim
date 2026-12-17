package main

import (
	"context"
	"flag"
	"log"
	"os"
	"os/signal"

	"rlcd-agent/internal/agent"
	"rlcd-agent/internal/config"
	"rlcd-agent/internal/seriallink"
)

func main() {
	flagConfig := flag.String("config", "provision.json", "配网 JSON 配置文件路径（忽略 WiFi 字段）")
	flagPort := flag.String("port", "", "串口设备（留空自动枚举 Espressif USB 串口，Windows 例：COM3）")
	flag.Parse()

	initConsole()
	log.SetFlags(log.LstdFlags)
	log.SetOutput(os.Stdout)

	cfg, err := config.Load(*flagConfig)
	if err != nil {
		log.Fatalf("读取配置失败: %v", err)
	}
	log.Printf("config loaded: vk=%s refresh=%ds ntfy=%s weather=%v",
		cfg.VkURL, cfg.RefreshS, cfg.NtfyTopic, cfg.WeatherEnabled())

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
	defer stop()

	link := &seriallink.Link{}
	a := agent.New(cfg, link)
	a.Run(ctx, *flagPort)
}
