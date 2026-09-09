package model

import (
	"grayime/internal/config"
	"strings"
)

// 只补充已知 API 路径中的版本段，保持服务域名、代理前缀和查询参数。
func v1Alternative(endpoint string, suffixes ...string) string {
	u, err := config.ParseHTTPURL(endpoint)
	if err != nil {
		return ""
	}
	path := strings.TrimRight(u.Path, "/")
	for _, suffix := range suffixes {
		if prefix, found := strings.CutSuffix(path, suffix); found {
			if strings.HasSuffix(prefix, "/v1") {
				return ""
			}
			u.Path, u.RawPath = prefix+"/v1"+suffix, ""
			return u.String()
		}
	}
	return ""
}
