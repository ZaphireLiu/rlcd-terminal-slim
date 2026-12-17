//go:build windows

package main

import "syscall"

var (
	kernel32             = syscall.NewLazyDLL("kernel32.dll")
	procSetConsoleCP     = kernel32.NewProc("SetConsoleCP")
	procSetConsoleOutput = kernel32.NewProc("SetConsoleOutputCP")
)

func initConsole() {
	const utf8CodePage = 65001
	_, _, _ = procSetConsoleCP.Call(utf8CodePage)
	_, _, _ = procSetConsoleOutput.Call(utf8CodePage)
}
