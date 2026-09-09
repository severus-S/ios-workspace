package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"grayime/internal/microsoftimport"
	"os"
	"path/filepath"
)

func main() {
	directory := flag.String("data-dir", filepath.Join(os.Getenv("APPDATA"), "Gray-IME"), "个人词库目录")
	flag.Parse()
	args := flag.Args()
	if len(args) == 0 {
		fmt.Fprintln(os.Stderr, "用法：gray-dict [--data-dir 路径] import 文件... | list | undo 批次编号")
		os.Exit(2)
	}
	manager := microsoftimport.New(*directory)
	var value any
	var err error
	switch args[0] {
	case "import":
		value, err = manager.Import(args[1:])
	case "list":
		value, err = manager.List()
	case "undo":
		if len(args) != 2 {
			err = fmt.Errorf("需要指定批次编号")
		} else {
			value, err = manager.Undo(args[1])
		}
	default:
		err = fmt.Errorf("未知命令")
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	encoder := json.NewEncoder(os.Stdout)
	encoder.SetIndent("", "  ")
	encoder.Encode(value)
}
