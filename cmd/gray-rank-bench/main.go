package main

import (
	"context"
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"path/filepath"

	"grayime/internal/localrank"
)

func main() {
	exe, _ := os.Executable()
	root := flag.String("models", filepath.Join(filepath.Dir(exe), "local-ai"), "bundled model and runtime directory")
	repeats := flag.Int("repeats", 64, "repeated scoring calls per configuration")
	flag.Parse()
	if *repeats < 32 || *repeats > 1024 {
		fmt.Fprintln(os.Stderr, "repeats must be between 32 and 1024")
		os.Exit(2)
	}
	if err := localrank.InitRuntime(filepath.Join(*root, "runtime", "onnxruntime.dll")); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	report := localrank.Calibrate(context.Background(), *root, *repeats)
	encoder := json.NewEncoder(os.Stdout)
	encoder.SetIndent("", "  ")
	if err := encoder.Encode(report); err != nil || report.Best.Model == "" {
		os.Exit(1)
	}
}
