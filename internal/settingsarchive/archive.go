package settingsarchive

import (
	"encoding/json"
	"errors"

	"grayime/internal/appearance"
	"grayime/internal/config"
)

type Document struct {
	Format     string             `json:"format"`
	Version    int                `json:"version"`
	Options    config.Options     `json:"options"`
	Appearance appearance.Archive `json:"appearance"`
	APIKey     *string            `json:"api_key,omitempty"`
}

func Export(store *config.Store, look *appearance.Manager, includeKey bool) (Document, error) {
	result := Document{Format: "gray-ime-settings", Version: 1, Options: store.View().Options}
	var err error
	result.Appearance, err = look.Export()
	if err != nil {
		return Document{}, err
	}
	if includeKey {
		view, key, err := store.Snapshot()
		if err != nil {
			return Document{}, err
		}
		result.Options = view.Options
		result.APIKey = &key
	}
	return result, nil
}

func (d Document) Validate() error {
	if d.Format != "gray-ime-settings" || d.Version != 1 {
		return errors.New("unsupported_settings_archive")
	}
	encoded, err := json.Marshal(d)
	if err != nil || len(encoded) > 128*1024 {
		return errors.New("settings_archive_too_large")
	}
	if err = d.Options.Validate(); err != nil {
		return err
	}
	if d.APIKey != nil && len(*d.APIKey) > 8192 {
		return errors.New("key_too_long")
	}
	return d.Appearance.Options.Validate()
}

func Import(store *config.Store, look *appearance.Manager, document Document) (appearance.View, error) {
	if err := document.Validate(); err != nil {
		return appearance.View{}, err
	}
	update := config.Update{Options: document.Options, KeyAction: "keep"}
	if document.APIKey != nil {
		update.KeyAction = "replace"
		update.APIKey = *document.APIKey
	} else if document.Options.APIURL != store.View().Options.APIURL {
		// 不把原服务的密钥带到导入文件指定的新地址。
		update.KeyAction = "clear"
	}
	return look.Import(document.Appearance, func() error { return store.Save(update) })
}
