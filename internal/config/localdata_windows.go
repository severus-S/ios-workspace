package config

// Personal model snapshots use the same current-user DPAPI protection as keys.
func ProtectLocalData(data []byte) ([]byte, error)   { return protect(data) }
func UnprotectLocalData(data []byte) ([]byte, error) { return unprotect(data) }
