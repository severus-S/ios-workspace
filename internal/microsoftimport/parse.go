package microsoftimport

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"unicode/utf16"
	"unicode/utf8"
)

// 原始编码与未知词频保留在批次中，不把转换权重伪装成微软使用次数。
type Entry struct {
	Text              string `json:"text"`
	Kind              string `json:"kind"`
	OriginalCode      string `json:"original_code,omitempty"`
	Code              string `json:"code,omitempty"`
	Rank              int    `json:"rank,omitempty"`
	OriginalFrequency *int   `json:"original_frequency"`
	Source            string `json:"source"`
	Record            int    `json:"record"`
	Status            string `json:"status"`
	Reason            string `json:"reason,omitempty"`
}
type Source struct {
	Name    string `json:"name"`
	SHA256  string `json:"sha256"`
	Bytes   int    `json:"bytes"`
	Format  string `json:"format"`
	Records int    `json:"records"`
}

func text16(data []byte) (string, error) {
	if len(data)%2 != 0 {
		return "", errors.New("odd_utf16_length")
	}
	units := make([]uint16, len(data)/2)
	for i := range units {
		units[i] = binary.LittleEndian.Uint16(data[i*2:])
	}
	for i := 0; i < len(units); i++ {
		if units[i] >= 0xd800 && units[i] <= 0xdbff {
			if i+1 >= len(units) || units[i+1] < 0xdc00 || units[i+1] > 0xdfff {
				return "", errors.New("invalid_utf16")
			}
			i++
		} else if units[i] >= 0xdc00 && units[i] <= 0xdfff {
			return "", errors.New("invalid_utf16")
		}
	}
	return string(utf16.Decode(units)), nil
}
func u32(data []byte, offset int) int { return int(binary.LittleEndian.Uint32(data[offset:])) }
func hash(data []byte) string         { value := sha256.Sum256(data); return hex.EncodeToString(value[:]) }

func ParseFile(path string) (Source, []Entry, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return Source{}, nil, err
	}
	return Parse(filepath.Base(path), data)
}
func Parse(name string, data []byte) (Source, []Entry, error) {
	source := Source{Name: name, SHA256: hash(data), Bytes: len(data)}
	if len(data) > 32*1024*1024 {
		return source, nil, errors.New("source_too_large")
	}
	var entries []Entry
	switch {
	case bytes.HasPrefix(data, []byte{0x55, 0xaa, 0x88, 0x81, 2, 0, 0x60, 0, 0x55, 0xaa, 0x55, 0xaa}):
		source.Format = "mspy_udl"
		if len(data) < 0x2400 {
			return source, nil, errors.New("truncated_udl_header")
		}
		count := u32(data, 12)
		if count > (len(data)-0x2400)/60 {
			return source, nil, errors.New("truncated_udl_records")
		}
		source.Records = count
		for i := 0; i < count; i++ {
			record := data[0x2400+i*60 : 0x2400+(i+1)*60]
			length := int(record[10])
			if length < 1 || length > 12 {
				return source, nil, fmt.Errorf("invalid_udl_length_at_%d", i+1)
			}
			word, err := text16(record[12 : 12+length*2])
			if err != nil {
				return source, nil, err
			}
			codes := make([]string, length)
			for j := 0; j < length; j++ {
				index := int(binary.LittleEndian.Uint16(record[12+length*2+j*2:]))
				if index >= len(pinyinIndex) {
					return source, nil, fmt.Errorf("invalid_pinyin_at_%d", i+1)
				}
				codes[j] = pinyinIndex[index]
			}
			code := strings.Join(codes, " ")
			entry := Entry{Text: word, Kind: "learned", OriginalCode: code, Code: code, Source: name, Record: i + 1, Status: "active"}
			if utf8.RuneCountInString(word) != length {
				entry.Status = "reference"
				entry.Reason = "syllable_count_mismatch"
			}
			entries = append(entries, entry)
		}
	case bytes.HasPrefix(data, []byte("mschxudp")):
		source.Format = "msudp"
		if len(data) < 64 {
			return source, nil, errors.New("truncated_phrase_header")
		}
		table, start, end, count := u32(data, 16), u32(data, 20), u32(data, 24), u32(data, 28)
		if end != len(data) || table < 64 || table > start || start > end || count > (start-table)/4 {
			return source, nil, errors.New("invalid_phrase_offsets")
		}
		source.Records = count
		positions := make([]int, count+1)
		positions[count] = end
		for i := 0; i < count; i++ {
			positions[i] = start + u32(data, table+i*4)
			if positions[i] < start || positions[i] >= end || i > 0 && positions[i] <= positions[i-1] {
				return source, nil, errors.New("invalid_phrase_offset")
			}
		}
		for i := 0; i < count; i++ {
			record := data[positions[i]:positions[i+1]]
			if len(record) < 20 {
				return source, nil, errors.New("truncated_phrase")
			}
			read := func(offset int) (string, int, error) {
				cursor := offset
				for cursor+2 <= len(record) && (record[cursor] != 0 || record[cursor+1] != 0) {
					cursor += 2
				}
				if cursor+2 > len(record) {
					return "", 0, errors.New("missing_phrase_terminator")
				}
				value, err := text16(record[offset:cursor])
				return value, cursor + 2, err
			}
			code, next, err := read(16)
			if err != nil {
				return source, nil, err
			}
			if next != int(binary.LittleEndian.Uint16(record[4:])) {
				return source, nil, errors.New("invalid_phrase_text_offset")
			}
			word, finish, err := read(next)
			if err != nil || finish != len(record) {
				return source, nil, errors.New("invalid_phrase_text")
			}
			entry := Entry{Text: word, Kind: "phrase", OriginalCode: code, Code: strings.ToLower(code), Rank: int(record[6]), Source: name, Record: i + 1, Status: "active"}
			if entry.Rank < 1 || entry.Rank > 9 {
				entry.Status = "reference"
				entry.Reason = "invalid_rank"
			}
			entries = append(entries, entry)
		}
	case strings.EqualFold(filepath.Ext(name), ".txt") && utf8.Valid(bytes.TrimPrefix(data, []byte{0xef, 0xbb, 0xbf})):
		source.Format = "plain_words"
		for i, line := range strings.Split(strings.TrimPrefix(string(data), "\ufeff"), "\n") {
			line = strings.TrimSpace(line)
			if line == "" {
				continue
			}
			entries = append(entries, Entry{Text: line, Kind: "reference", Source: name, Record: i + 1, Status: "reference", Reason: "no_trigger_code"})
		}
		source.Records = len(entries)
	default:
		return source, nil, errors.New("unsupported_microsoft_export")
	}
	for i := range entries {
		entry := &entries[i]
		if entry.Text == "" || strings.ContainsAny(entry.Text+entry.Code, "\x00\r\n\t") || strings.HasPrefix(entry.Text, "#") {
			entry.Status = "reference"
			entry.Reason = "not_representable_as_rime_entry"
		}
	}
	return source, entries, nil
}
