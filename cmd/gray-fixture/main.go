// 本机集成验证接口，不作为输入法的默认服务。
package main

import (
	"context"
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"os/signal"
	"time"

	"grayime/internal/model"
)

func main() {
	ready := flag.String("ready-file", "", "写入本机测试接口的地址")
	flag.Parse()
	provider, stop, err := model.StartDemo(195 * time.Millisecond)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	defer stop()
	data, _ := json.Marshal(map[string]any{"endpoint": provider.Endpoint(), "pid": os.Getpid(), "fixture": true})
	if *ready != "" {
		if err := os.WriteFile(*ready, data, 0600); err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
	}
	fmt.Println(string(data))
	ctx, cancel := signal.NotifyContext(context.Background(), os.Interrupt)
	defer cancel()
	<-ctx.Done()
}
