package protocol

import (
	"bytes"
	"encoding/binary"
	"testing"
)

type fragmentedWriter struct{ bytes.Buffer }

func (w *fragmentedWriter) Write(p []byte) (int, error) {
	if len(p) > 2 {
		p = p[:2]
	}
	return w.Buffer.Write(p)
}

func TestFramingHandlesPartialWritesAndMultipleMessages(t *testing.T) {
	var wire fragmentedWriter
	for _, id := range []string{"一", "二"} {
		if err := Write(&wire, Response{Version: Version, ID: id}); err != nil {
			t.Fatal(err)
		}
	}
	for _, id := range []string{"一", "二"} {
		var response Response
		if err := Read(&wire, &response); err != nil {
			t.Fatal(err)
		}
		if response.ID != id {
			t.Fatalf("got %q, want %q", response.ID, id)
		}
	}
}

func TestFramingRejectsOversizeAndTrailingPayload(t *testing.T) {
	var wire bytes.Buffer
	_ = binary.Write(&wire, binary.LittleEndian, uint32(MaxFrameBytes+1))
	var response Response
	if Read(&wire, &response) == nil {
		t.Fatal("oversize length was accepted")
	}
	wire.Reset()
	body := []byte(`{"version":1,"id":"x"} {}`)
	_ = binary.Write(&wire, binary.LittleEndian, uint32(len(body)))
	wire.Write(body)
	if Read(&wire, &response) == nil {
		t.Fatal("multiple JSON values in one frame were accepted")
	}
}
