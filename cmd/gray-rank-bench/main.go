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
	eval := flag.String("eval-file", "", "optional upstream held-out pool JSONL")
	flag.Parse()
	if *repeats < 32 || *repeats > 1024 {
		fmt.Fprintln(os.Stderr, "repeats must be between 32 and 1024")
		os.Exit(2)
	}
	if err := localrank.InitRuntime(filepath.Join(*root, "runtime", "onnxruntime.dll")); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	encoder := json.NewEncoder(os.Stdout)
	encoder.SetIndent("", "  ")
	if *eval != "" {
		var scores []localrank.Evaluation
		for _, name := range []string{"25M", "8M"} {
			score, err := localrank.EvaluatePool(context.Background(), *root, *eval, localrank.Setup{Model: name, Provider: localrank.CPU, Threads: 4})
			if err != nil {
				fmt.Fprintln(os.Stderr, err)
				os.Exit(1)
			}
			scores = append(scores, score)
		}
		if err := encoder.Encode(scores); err != nil {
			os.Exit(1)
		}
		return
	}
	report := localrank.Calibrate(context.Background(), *root, *repeats)
	if err := encoder.Encode(report); err != nil || report.Best.Model == "" {
		os.Exit(1)
	}
}
