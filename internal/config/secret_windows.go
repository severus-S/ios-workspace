package config

import (
	"errors"
	"unsafe"

	"golang.org/x/sys/windows"
)

func protect(value []byte) ([]byte, error)   { return crypt(value, true) }
func unprotect(value []byte) ([]byte, error) { return crypt(value, false) }

func crypt(value []byte, encrypt bool) ([]byte, error) {
	if len(value) == 0 {
		return nil, nil
	}
	input := windows.DataBlob{Size: uint32(len(value)), Data: &value[0]}
	var output windows.DataBlob
	var err error
	if encrypt {
		err = windows.CryptProtectData(&input, nil, nil, 0, nil, windows.CRYPTPROTECT_UI_FORBIDDEN, &output)
	} else {
		err = windows.CryptUnprotectData(&input, nil, nil, 0, nil, windows.CRYPTPROTECT_UI_FORBIDDEN, &output)
	}
	if err != nil {
		return nil, errors.New("windows_credential_protection_failed")
	}
	defer windows.LocalFree(windows.Handle(unsafe.Pointer(output.Data)))
	return append([]byte(nil), unsafe.Slice(output.Data, int(output.Size))...), nil
}
