package transport

import (
	"errors"
	"fmt"
	"net"
	"strings"

	winio "github.com/Microsoft/go-winio"
	"golang.org/x/sys/windows"
)

func Path(name string) (string, error) {
	if name == "" || len(name) > 128 || strings.IndexFunc(name, func(c rune) bool {
		return !(c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '-' || c == '_')
	}) >= 0 {
		return "", errors.New("invalid_pipe_name")
	}
	return `\\.\pipe\` + name, nil
}

func Listen(name string) (net.Listener, error) {
	path, err := Path(name)
	if err != nil {
		return nil, err
	}
	current, err := windows.GetCurrentProcessToken().GetTokenUser()
	if err != nil {
		return nil, fmt.Errorf("pipe_identity: %w", err)
	}
	// 只允许当前用户，go-winio 还会拒绝远程管道客户端。
	listener, err := winio.ListenPipe(path, &winio.PipeConfig{SecurityDescriptor: "D:P(A;;GA;;;" + current.User.Sid.String() + ")", InputBufferSize: 65536, OutputBufferSize: 65536})
	if err != nil {
		return nil, fmt.Errorf("pipe_listen: %w", err)
	}
	return listener, nil
}
