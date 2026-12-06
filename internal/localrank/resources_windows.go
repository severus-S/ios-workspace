package localrank

import (
	"runtime"
	"time"
	"unsafe"

	"golang.org/x/sys/windows"
)

var kernel32 = windows.NewLazySystemDLL("kernel32.dll")
var setThreadPriority = kernel32.NewProc("SetThreadPriority")
var getProcessMemoryInfo = kernel32.NewProc("K32GetProcessMemoryInfo")

type processMemory struct {
	Size, Faults                             uint32
	PeakWorkingSet, WorkingSet               uintptr
	PeakPaged, Paged, PeakNonPaged, NonPaged uintptr
	Pagefile, PeakPagefile                   uintptr
}

func backgroundThread() func() {
	runtime.LockOSThread()
	thread := uintptr(windows.CurrentThread())
	// THREAD_PRIORITY_BELOW_NORMAL is -1.
	setThreadPriority.Call(thread, ^uintptr(0))
	return func() {
		setThreadPriority.Call(thread, 0)
		runtime.UnlockOSThread()
	}
}

func resourceSnapshot() (uint64, time.Duration) {
	process := windows.CurrentProcess()
	var memory processMemory
	memory.Size = uint32(unsafe.Sizeof(memory))
	getProcessMemoryInfo.Call(uintptr(process), uintptr(unsafe.Pointer(&memory)), uintptr(memory.Size))
	var creation, exit, kernel, user windows.Filetime
	var used time.Duration
	if windows.GetProcessTimes(process, &creation, &exit, &kernel, &user) == nil {
		nanos := func(t windows.Filetime) time.Duration {
			return time.Duration(uint64(t.HighDateTime)<<32|uint64(t.LowDateTime)) * 100
		}
		used = nanos(kernel) + nanos(user)
	}
	return uint64(memory.WorkingSet), used
}

func replaceSnapshot(source, destination string) error {
	from, err := windows.UTF16PtrFromString(source)
	if err != nil {
		return err
	}
	to, err := windows.UTF16PtrFromString(destination)
	if err != nil {
		return err
	}
	return windows.MoveFileEx(from, to, windows.MOVEFILE_REPLACE_EXISTING|windows.MOVEFILE_WRITE_THROUGH)
}
