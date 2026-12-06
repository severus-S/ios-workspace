package main

import (
	"context"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"os/signal"
	"path/filepath"
	"sync"
	"time"

	"grayime/internal/config"
	"grayime/internal/model"
	"grayime/internal/service"
	"grayime/internal/transport"
)

func main() {
	if err := run(); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

func run() error {
	pipe := flag.String("pipe", "", "当前用户的命名管道名称")
	configPath := flag.String("config", "", "显式模型配置文件")
	dataDirectory := flag.String("data-dir", "", "独立用户设置目录，支持本地设置界面")
	demo := flag.Bool("demo", false, "使用本机模拟 HTTP 模型，不访问外部 API")
	delay := flag.Int("demo-delay-ms", 195, "模拟模型首个分片前的等待，不代表实测")
	flag.Parse()
	modes := 0
	if *demo {
		modes++
	}
	if *configPath != "" {
		modes++
	}
	if *dataDirectory != "" {
		modes++
	}
	if modes != 1 || *delay < 0 || *delay > 5000 {
		return errors.New("必须且只能选择 --demo、--config 或 --data-dir")
	}
	var provider model.Provider
	var control *service.Control
	if *demo {
		httpProvider, closeDemo, err := model.StartDemo(time.Duration(*delay) * time.Millisecond)
		if err != nil {
			return err
		}
		defer closeDemo()
		provider = httpProvider
	} else if *dataDirectory != "" {
		store, err := config.Open(*dataDirectory)
		if err != nil {
			return err
		}
		control = service.NewControl(store)
		provider = control
	} else {
		file, err := os.Open(*configPath)
		if err != nil {
			return err
		}
		defer file.Close()
		var config model.Config
		decoder := json.NewDecoder(io.LimitReader(file, 65536))
		decoder.DisallowUnknownFields()
		if err := decoder.Decode(&config); err != nil {
			return errors.New("invalid_config_json")
		}
		var trailing any
		if decoder.Decode(&trailing) != io.EOF {
			return errors.New("trailing_config_json")
		}
		provider, err = model.NewHTTP(config)
		if err != nil {
			return err
		}
	}
	listener, err := transport.Listen(*pipe)
	if err != nil {
		return err
	}
	defer listener.Close()
	ctx, cancel := signal.NotifyContext(context.Background(), os.Interrupt)
	defer cancel()
	if control != nil {
		executable, err := os.Executable()
		if err != nil {
			return err
		}
		control.StartRanker(ctx, filepath.Join(filepath.Dir(executable), "local-ai"), config.ProtectLocalData, config.UnprotectLocalData)
	}
	stopClose := context.AfterFunc(ctx, func() { _ = listener.Close() })
	defer stopClose()
	var connections sync.WaitGroup
	defer connections.Wait()
	fmt.Printf("Gray-IME 辅助进程已启动，pipe=%s，demo=%t；未启用屏幕捕获。\n", *pipe, *demo)
	for {
		conn, err := listener.Accept()
		if err != nil {
			if ctx.Err() != nil {
				return nil
			}
			cancel()
			return err
		}
		connections.Add(1)
		go func() {
			defer connections.Done()
			defer conn.Close()
			session := service.New(provider)
			if control != nil {
				session = service.NewManaged(control)
			}
			_ = session.Serve(ctx, conn)
		}()
	}
}
