package microsoftimport

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"unicode/utf16"
)

func fixtureUTF16(text string) []byte {
	units := utf16.Encode([]rune(text))
	data := make([]byte, len(units)*2)
	for i, value := range units {
		binary.LittleEndian.PutUint16(data[i*2:], value)
	}
	return data
}
func fixtureUDL(words map[string]string) []byte {
	data := make([]byte, 0x2400+60*len(words))
	copy(data, []byte{0x55, 0xaa, 0x88, 0x81, 2, 0, 0x60, 0, 0x55, 0xaa, 0x55, 0xaa})
	binary.LittleEndian.PutUint32(data[12:], uint32(len(words)))
	i := 0
	for text, code := range words {
		record := data[0x2400+i*60:]
		word := fixtureUTF16(text)
		record[10] = byte(len(word) / 2)
		copy(record[12:], word)
		for j, syllable := range strings.Fields(code) {
			found := false
			for k, value := range pinyinIndex {
				if syllable == value {
					binary.LittleEndian.PutUint16(record[12+len(word)+j*2:], uint16(k))
					found = true
					break
				}
			}
			if !found {
				panic("unknown fixture syllable")
			}
		}
		i++
	}
	return data
}
func fixturePhrase(text, code string, rank byte) []byte {
	word, trigger := fixtureUTF16(text), fixtureUTF16(code)
	data := make([]byte, 68+20+len(word)+len(trigger))
	copy(data, []byte("mschxudp"))
	binary.LittleEndian.PutUint32(data[16:], 64)
	binary.LittleEndian.PutUint32(data[20:], 68)
	binary.LittleEndian.PutUint32(data[24:], uint32(len(data)))
	binary.LittleEndian.PutUint32(data[28:], 1)
	record := data[68:]
	binary.LittleEndian.PutUint16(record[4:], uint16(len(trigger)+18))
	record[6] = rank
	copy(record[16:], trigger)
	copy(record[18+len(trigger):], word)
	return data
}
func TestParsesBothBinaryFormatsWithoutInventedFrequency(t *testing.T) {
	source, entries, err := Parse("sample.dat", fixtureUDL(map[string]string{"流式": "liu shi"}))
	if err != nil || source.Format != "mspy_udl" || len(entries) != 1 || entries[0].Code != "liu shi" || entries[0].OriginalFrequency != nil {
		t.Fatalf("%+v %+v %v", source, entries, err)
	}
	source, entries, err = Parse("phrases.dat", fixturePhrase("测试短语", "csdy", 2))
	if err != nil || source.Format != "msudp" || entries[0].Code != "csdy" || entries[0].Rank != 2 || entries[0].Text != "测试短语" {
		t.Fatalf("%+v %+v %v", source, entries, err)
	}
	truncated := fixtureUDL(map[string]string{"流式": "liu shi"})
	truncated = truncated[:len(truncated)-1]
	if _, _, err := Parse("broken.dat", truncated); err == nil {
		t.Fatal("truncated records accepted")
	}
}
func TestBatchUndoRetainsOtherSourcesAndLearning(t *testing.T) {
	directory := t.TempDir()
	sources := t.TempDir()
	first, second, phrases, plain := filepath.Join(sources, "first.dat"), filepath.Join(sources, "second.dat"), filepath.Join(sources, "phrases.dat"), filepath.Join(sources, "words.txt")
	os.WriteFile(first, fixtureUDL(map[string]string{"流式": "liu shi"}), 0600)
	os.WriteFile(second, fixtureUDL(map[string]string{"流式": "liu shi", "接口": "jie kou"}), 0600)
	os.WriteFile(phrases, fixturePhrase("测试短语", "csdy", 1), 0600)
	os.WriteFile(plain, []byte("0\n流式\n待定词\n"), 0600)
	learning := filepath.Join(directory, "learning-kept.txt")
	os.WriteFile(learning, []byte("existing-user-learning"), 0600)
	manager := New(directory)
	a, err := manager.Import([]string{first, phrases, plain})
	if err != nil {
		t.Fatal(err)
	}
	if a.Learned != 1 || a.Phrases != 1 || a.CoveredReferences != 1 || a.References != 2 {
		t.Fatalf("%+v", a)
	}
	b, err := manager.Import([]string{second})
	if err != nil {
		t.Fatal(err)
	}
	if _, err := manager.Undo(a.ID); err != nil {
		t.Fatal(err)
	}
	dictionary, _ := os.ReadFile(filepath.Join(directory, "gray_user_words.dict.yaml"))
	if strings.Count(string(dictionary), "流式\tliu shi") != 1 || !strings.Contains(string(dictionary), "接口\tjie kou") {
		t.Fatal("undo removed shared entries")
	}
	shortcuts, _ := os.ReadFile(filepath.Join(directory, "gray_user_phrases.txt"))
	if strings.Contains(string(shortcuts), "测试短语") {
		t.Fatal("undone shortcut remains active")
	}
	state, _ := os.ReadFile(learning)
	if string(state) != "existing-user-learning" {
		t.Fatal("learning state changed")
	}
	os.WriteFile(filepath.Join(directory, "gray_user_words.dict.yaml"), append(dictionary, []byte("# manual change\n")...), 0600)
	if _, err := manager.Undo(b.ID); err == nil {
		t.Fatal("manual edits were overwritten")
	}
	batches, err := manager.List()
	if err != nil || len(batches) != 2 || !batches[1].Active {
		t.Fatalf("%+v %v", batches, err)
	}
}
