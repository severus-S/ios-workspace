package localrank

import (
	"grayime/internal/config"
	"os"
	"testing"
	"time"
)

func TestPersonalGeneralizationAndRecovery(t *testing.T) {
	path := t.TempDir()
	p := openPersonal(path, config.ProtectLocalData, config.UnprotectLocalData)
	today := time.Now()
	for i := range 12 {
		p.train(p.features("shi", "早上想试", "一下", "", "是"),
			[][]feature{p.features("shi", "早上想试", "一下", "", "试")}, false, today.Add(time.Duration(i)*3*time.Second), 90, 1024)
	}
	rank := func(p *personal, context string) float64 {
		return p.score(p.features("shi", context, "看看", "", "是"), day(today), 90) - p.score(p.features("shi", context, "看看", "", "试"), day(today), 90)
	}
	if common, unrelated := rank(p, "下午准备试"), rank(p, "今天的情况"); common <= 0.1 || common <= unrelated*1.5 {
		t.Fatalf("context did not generalize: similar=%v different=%v", common, unrelated)
	}
	if err := p.save(); err != nil {
		t.Fatal(err)
	}
	p.train(p.features("shi", "日常", "", "", "事"), nil, true, today, 90, 1024)
	if err := p.save(); err != nil {
		t.Fatal(err)
	}
	second := openPersonal(path, config.ProtectLocalData, config.UnprotectLocalData)
	if second.data.Updates != 13 {
		t.Fatalf("loaded %d updates", second.data.Updates)
	}
	if err := os.WriteFile(p.file, []byte("damaged"), 0600); err != nil {
		t.Fatal(err)
	}
	fallback := openPersonal(path, config.ProtectLocalData, config.UnprotectLocalData)
	if fallback.data.Updates != 12 || rank(fallback, "下午准备试") <= 0.1 {
		t.Fatal("backup was not restored")
	}
	for _, value := range []string{"银行卡", "123 4567", "Authorization: Bearer secret", "123456199001011234", "ghp_abc"} {
		if !sensitive(value) {
			t.Errorf("sensitive content missed")
		}
	}
}
