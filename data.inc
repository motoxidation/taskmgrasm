; data.inc - strings, buffers, imports, manifest. no code. just stuff

; one section for all of it. every section gets padded to 512 bytes on disk,
; so five of them was a kilobyte and a half of nothing. imports and the manifest
; live in here too, and the zero-filled buffers go last so they cost 0 bytes
section '.data' data readable writeable

  _class    du 'tm',0
  _lvclass  du 'SysListView32',0
  _idle     du 'System Idle Process',0
  _c0       du 'Name',0
  _c1       du 'PID',0
  _c2       du 'CPU %',0
  _c3       du 'Memory',0
  _c4       du 'Private',0
  _c5       du 'Threads',0
  _c6       du 'Handles',0
  _fmtU     du '%u',0
  _fmtDec   du '%u.%u',0
  _fmtMB    du '%u.%u MB',0
  _fmtTitle du 'tm   |   CPU %u.%u%%   |   RAM %u.%u / %u.%u GB   |   %u processes, %u threads   |   %u ms%s%s',0
  _paused   du '   |   PAUSED',0
  _admin    du '   |   admin',0
  _empty    du 0
  _mKill    du 'End process',9,'Del',0
  _mTree    du 'End process tree',9,'Shift+Del',0
  _mOpen    du 'Open file location',0
  _mPri     du 'Set priority',0
  _mTop     du 'Always on top',0
  _mAdmin   du 'Restart as administrator',0
  _p0       du 'High',0
  _p1       du 'Above normal',0
  _p2       du 'Normal',0
  _p3       du 'Below normal',0
  _p4       du 'Idle',0
  _fmtKill  du 'End %s (PID %u)?',13,10,13,10,'Anything unsaved in it is gone.',0
  _fmtTree  du 'End %s (PID %u) and every process it started?',13,10,13,10,'Anything unsaved in any of them is gone.',0
  _msgNice  du 'That one is the kernel. Ending it would end Windows.',0
  _msgElevate du 'Access denied. Windows wants an administrator for this one.',13,10,13,10,'Restart tm as administrator?',0
  _msgProt  du 'Access denied, even as administrator. Windows protects that process and won',39,'t let anything touch it.',0
  _fmtErr   du 'Windows said no. Error %u.',0
  _fmtSelect du '/select,"%s"',0
  _runas    du 'runas',0
  _explorer du 'explorer.exe',0

  align 8
  colname   dq _c0,_c1,_c2,_c3,_c4,_c5,_c6
  colw      dd 230,64,64,96,96,64,72
  intervals dd 250,500,1000,2000,5000
  priname   dq _p0,_p1,_p2,_p3,_p4
  priclass  dd 80h,8000h,20h,4000h,40h
  tokpriv   dd 1,20,0,2         ; one privilege: luid 20 is SeDebugPrivilege, 2 is "enabled"

  wc        WNDCLASSEX sizeof.WNDCLASSEX,0,WindowProc,0,0,0,0,0,COLOR_WINDOW+1,0,_class,0
  icc       dd 8,ICC_LISTVIEW_CLASSES
  ivIdx     dd 2                ; 1000 ms. once a second, like a heartbeat, not a hummingbird
  sortCol   dd 2                ; open sorted by cpu, because that's why you opened it
  sortDir   dd -1
  firstRun  dd 1
  paused    dd 0
  align 8
  cur       dq recsA
  prev      dq recsB
  snapsize  dq 80000h           ; 512k to start. grows if your machine is a zoo


  data import

  library kernel32,'KERNEL32.DLL',\
          user32,'USER32.DLL',\
          gdi32,'GDI32.DLL',\
          comctl32,'COMCTL32.DLL',\
          advapi32,'ADVAPI32.DLL',\
          shell32,'SHELL32.DLL',\
          ntdll,'NTDLL.DLL'

  import kernel32,\
         GetModuleHandleW,'GetModuleHandleW',\
         GetModuleFileNameW,'GetModuleFileNameW',\
         GetCurrentProcess,'GetCurrentProcess',\
         GetCurrentProcessId,'GetCurrentProcessId',\
         GetLastError,'GetLastError',\
         CloseHandle,'CloseHandle',\
         OpenProcess,'OpenProcess',\
         TerminateProcess,'TerminateProcess',\
         SetPriorityClass,'SetPriorityClass',\
         QueryFullProcessImageNameW,'QueryFullProcessImageNameW',\
         ExitProcess,'ExitProcess',\
         VirtualAlloc,'VirtualAlloc',\
         VirtualFree,'VirtualFree',\
         GetSystemTimes,'GetSystemTimes',\
         GlobalMemoryStatusEx,'GlobalMemoryStatusEx',\
         CompareStringOrdinal,'CompareStringOrdinal',\
         lstrlenW,'lstrlenW',\
         lstrcpynW,'lstrcpynW'

  import user32,\
         RegisterClassExW,'RegisterClassExW',\
         CreateWindowExW,'CreateWindowExW',\
         DefWindowProcW,'DefWindowProcW',\
         GetMessageW,'GetMessageW',\
         TranslateMessage,'TranslateMessage',\
         DispatchMessageW,'DispatchMessageW',\
         PostQuitMessage,'PostQuitMessage',\
         SendMessageW,'SendMessageW',\
         MoveWindow,'MoveWindow',\
         SetFocus,'SetFocus',\
         SetTimer,'SetTimer',\
         KillTimer,'KillTimer',\
         InvalidateRect,'InvalidateRect',\
         SetWindowTextW,'SetWindowTextW',\
         LoadIconW,'LoadIconW',\
         LoadCursorW,'LoadCursorW',\
         SystemParametersInfoW,'SystemParametersInfoW',\
         GetDpiForSystem,'GetDpiForSystem',\
         CreatePopupMenu,'CreatePopupMenu',\
         AppendMenuW,'AppendMenuW',\
         TrackPopupMenu,'TrackPopupMenu',\
         CheckMenuItem,'CheckMenuItem',\
         GetCursorPos,'GetCursorPos',\
         GetKeyState,'GetKeyState',\
         SetWindowPos,'SetWindowPos',\
         MessageBoxW,'MessageBoxW',\
         DestroyWindow,'DestroyWindow',\
         wsprintfW,'wsprintfW'

  import advapi32,\
         OpenProcessToken,'OpenProcessToken',\
         AdjustTokenPrivileges,'AdjustTokenPrivileges'

  import shell32,\
         ShellExecuteW,'ShellExecuteW'

  import gdi32,\
         CreateFontIndirectW,'CreateFontIndirectW'

  import comctl32,\
         InitCommonControlsEx,'InitCommonControlsEx'

  import ntdll,\
         NtQuerySystemInformation,'NtQuerySystemInformation'

  end data

; a manifest, so we get the common controls from this century and windows
; stops blurring us on high dpi screens like it's doing us a favor
  data resource

  directory RT_MANIFEST,manifests
  resource manifests,1,LANG_NEUTRAL,manifest
  resdata manifest
    db '<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">'
    db '<dependency><dependentAssembly><assemblyIdentity type="win32" '
    db 'name="Microsoft.Windows.Common-Controls" version="6.0.0.0" processorArchitecture="*" '
    db 'publicKeyToken="6595b64144ccf1df" language="*"/></dependentAssembly></dependency>'
    db '<application xmlns="urn:schemas-microsoft-com:asm.v3"><windowsSettings>'
    db '<dpiAware xmlns="http://schemas.microsoft.com/SMI/2005/WindowsSettings">true</dpiAware>'
    db '</windowsSettings></application></assembly>'
  endres
  end data

; everything below is uninitialized. it exists in memory, not in the file
  hwndMain   dq ?
  hlv        dq ?
  hfont      dq ?
  snapbuf    dq ?
  lastTotal  dq ?
  lastIdle   dq ?
  dTotal     dq ?
  sysCpu     dq ?
  totThreads dq ?
  selPid     dq ?
  t_cpuI     dq ?
  t_cpuF     dq ?
  t_usedI    dq ?
  t_usedF    dq ?
  t_totI     dq ?
  t_totF     dq ?
  t_procs    dq ?
  t_ms       dq ?
  t_pause    dq ?
  t_admin    dq ?
  htoken     dq ?
  hmenu      dq ?
  hpri       dq ?
  dpi        dd ?
  elevated   dd ?
  busy       dd ?
  iconic     dd ?
  ontop      dd ?
  pathlen    dd ?
  label pt
             rb 8
  count      dd ?
  prevCount  dd ?
  align 8
  msg        MSG
  label memst
             rb 64
  label ncm
             rb 504
  label lvc
             rb 64
  label lvi
             rb 88
  label hdi
             rb 72
  titlebuf   rb 512
  namebuf    rw 260
  msgbuf     rw 1024
  pathbuf    rw 1024
  argbuf     rw 1100
  idx        rd MAXP
  kmark      rb MAXP
  recsA      rb MAXP*RECSZ
  recsB      rb MAXP*RECSZ

