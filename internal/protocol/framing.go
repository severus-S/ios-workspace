package protocol

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"errors"
	"io"
)

const MaxFrameBytes = 6 * 1024 * 1024

// 命名管道使用字节模式；长度前缀解决分包和多个响应的边界问题。
func Read(r io.Reader, dst any) error {
	var size uint32
	if err := binary.Read(r, binary.LittleEndian, &size); err != nil {
		return err
	}
	if size == 0 || size > MaxFrameBytes {
		return errors.New("invalid_frame_size")
	}
	buf := make([]byte, int(size))
	if _, err := io.ReadFull(r, buf); err != nil {
		return err
	}
	decoder := json.NewDecoder(bytes.NewReader(buf))
	decoder.DisallowUnknownFields()
	if err := decoder.Decode(dst); err != nil {
		return errors.New("invalid_json")
	}
	var extra any
	if decoder.Decode(&extra) != io.EOF {
		return errors.New("trailing_json")
	}
	return nil
}

func Write(w io.Writer, value any) error {
	buf, err := json.Marshal(value)
	if err != nil {
		return err
	}
	if len(buf) > MaxFrameBytes {
		return errors.New("frame_too_large")
	}
	var header [4]byte
	binary.LittleEndian.PutUint32(header[:], uint32(len(buf)))
	for _, part := range [][]byte{header[:], buf} {
		for len(part) > 0 {
			n, err := w.Write(part)
			if err != nil {
				return err
			}
			if n == 0 {
				return io.ErrShortWrite
			}
			part = part[n:]
		}
	}
	return nil
}
