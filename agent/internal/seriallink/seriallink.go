// Package seriallink finds/opens the board's USB Serial/JTAG port and handles
// reconnects, forwarding framed protocol messages and raw firmware logs.
package seriallink

import (
	"context"
	"errors"
	"fmt"
	"io"
	"log"
	"runtime"
	"strings"
	"sync"
	"time"

	"go.bug.st/serial"
	"go.bug.st/serial/enumerator"

	"rlcd-agent/internal/proto"
)

type Handlers struct {
	OnConnect func()
	OnFrame   func([]byte)
	OnLog     func(string)
}

type Link struct {
	mu        sync.Mutex
	port      serial.Port
	connected bool
}

var ErrNotConnected = errors.New("serial not connected")

func (l *Link) Send(payload []byte) error {
	frame, err := proto.Encode(payload)
	if err != nil {
		return err
	}
	l.mu.Lock()
	defer l.mu.Unlock()
	if !l.connected || l.port == nil {
		return ErrNotConnected
	}
	if _, err := l.port.Write(frame); err != nil {
		// Force the reader loop to notice a dead connection.
		_ = l.port.Close()
		return err
	}
	return nil
}

func (l *Link) SendJSON(v any) error {
	b, err := proto.MarshalJSON(v)
	if err != nil {
		return err
	}
	return l.Send(b)
}

func (l *Link) Connected() bool {
	l.mu.Lock()
	defer l.mu.Unlock()
	return l.connected
}

func findPort(flag string) (string, error) {
	if flag != "" {
		return flag, nil
	}
	ports, err := enumerator.GetDetailedPortsList()
	if err != nil {
		return "", err
	}
	for _, p := range ports {
		if p.IsUSB && strings.EqualFold(p.VID, "303A") {
			return p.Name, nil
		}
	}
	// Some drivers report no USB metadata; allow an explicit -port in that case.
	return "", fmt.Errorf("未找到 Espressif USB 串口（可用 -port 指定）")
}

func sleepCtx(ctx context.Context, d time.Duration) bool {
	t := time.NewTimer(d)
	defer t.Stop()
	select {
	case <-ctx.Done():
		return false
	case <-t.C:
		return true
	}
}

func nextBackoff(d time.Duration) time.Duration {
	d *= 2
	if d > 5*time.Second {
		return 5 * time.Second
	}
	return d
}

// Run keeps the serial port open until ctx is cancelled.
func (l *Link) Run(ctx context.Context, portFlag string, h Handlers) {
	backoff := 500 * time.Millisecond
	for ctx.Err() == nil {
		name, err := findPort(portFlag)
		if err != nil {
			log.Printf("serial: %v", err)
			if !sleepCtx(ctx, 2*time.Second) {
				return
			}
			continue
		}
		mode := &serial.Mode{BaudRate: 115200}
		if runtime.GOOS == "windows" {
			// usbser.sys 关闭句柄时会拉低 DTR/RTS，ESP32-S3 USB Serial/JTAG
			// 会因此复位。Windows 下保持两路输出信号不激活，避免 agent
			// 断开/退出时板子重启。
			mode.InitialStatusBits = &serial.ModemOutputBits{DTR: false, RTS: false}
		}
		port, err := serial.Open(name, mode)
		if err != nil {
			log.Printf("serial open %s failed: %v", name, err)
			if !sleepCtx(ctx, backoff) {
				return
			}
			backoff = nextBackoff(backoff)
			continue
		}
		if err := port.SetReadTimeout(500 * time.Millisecond); err != nil {
			log.Printf("serial set timeout failed: %v", err)
		}

		l.mu.Lock()
		l.port = port
		l.connected = true
		l.mu.Unlock()
		log.Printf("serial connected: %s", name)
		backoff = 500 * time.Millisecond

		if h.OnConnect != nil {
			h.OnConnect()
		}

		parser := proto.NewParser(h.OnFrame, h.OnLog)
		buf := make([]byte, 1024)
		for ctx.Err() == nil {
			n, err := port.Read(buf)
			if n > 0 {
				parser.Feed(buf[:n])
			}
			if err != nil {
				if err == io.EOF {
					err = errors.New("EOF")
				}
				log.Printf("serial read error: %v", err)
				break
			}
		}
		parser.FlushLog()

		l.mu.Lock()
		l.connected = false
		l.port = nil
		l.mu.Unlock()
		_ = port.Close()
		log.Printf("serial disconnected")
		if !sleepCtx(ctx, backoff) {
			return
		}
		backoff = nextBackoff(backoff)
	}
}
