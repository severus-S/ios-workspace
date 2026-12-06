package localrank

import (
	"context"
	"math"
	"os"
	"path/filepath"
	"testing"
)

func TestReleasedGraphs(t *testing.T) {
	dir, library := os.Getenv("GRAY_RANK_MODELS"), os.Getenv("GRAY_ORT_DLL")
	if dir == "" || library == "" {
		t.Skip("pinned model assets are required")
	}
	if err := InitRuntime(library); err != nil {
		t.Fatal(err)
	}
	for _, id := range []string{"8M", "25M"} {
		t.Run(id, func(t *testing.T) {
			graph, err := OpenGraph(filepath.Join(dir, id), id, CPU, 2)
			if err != nil {
				t.Fatal(err)
			}
			defer graph.Close()
			words := []string{"北京", "背景", "北", "北方", "上海"}
			first, cold, err := graph.Score(context.Background(), "我们今天去", 48, words)
			if err != nil || len(first) != len(words) {
				t.Fatalf("first: %v %v", first, err)
			}
			second, warm, err := graph.Score(context.Background(), "我们今天去", 48, words)
			if err != nil || len(second) != len(words) {
				t.Fatalf("cached: %v %v", second, err)
			}
			if cold.ContextHit || !warm.ContextHit || warm.PrefixMisses != 0 {
				t.Fatalf("cold=%+v warm=%+v", cold, warm)
			}
			for i := range first {
				if math.Abs(float64(first[i]-second[i])) > 0.001 {
					t.Fatalf("cache changed score %d: %v %v", i, first, second)
				}
			}
			t.Logf("cold %+v warm %+v scores %v", cold, warm, first)
			canceled, cancel := context.WithCancel(context.Background())
			cancel()
			if _, _, err = graph.Score(canceled, "我想去", 48, words); err == nil {
				t.Fatal("cancellation ignored")
			}
		})
	}
}
