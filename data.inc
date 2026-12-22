; data.inc - strings, tables, imports, manifest, and the variables. no code.
;
; everything that never changes lives in the code section with the code.
; every section gets padded to 512 bytes on disk, so a separate one for
; constants is half a kilobyte of nothing. the variables get their own
; section, and since they start out zero it costs 0 bytes in the file

  s_tm      db 'tm',0
  fmtTitle  db 'tm  |  CPU %u.%u%%  |  RAM %u.%u / %u.%u GB  |  %u processes, %u threads  |  %u ms%s%s',0
  s_paused  db '  |  PAUSED'            ; no terminator: s_empty below is its zero. thrift
  s_empty   db 0
  s_admin   db '  |  admin',0
  fmtKill   db 'End %S (PID %u)?',0
  fmtTree   db 'End %S (PID %u) and everything it started?',0
  s_nice    db 'That one is the kernel. No.',0
  s_elev    db 'Access denied. Restart tm as administrator?',0
  s_prot    db 'Access denied, even as admin. Windows protects that one.',0
  fmtErr    db 'Windows said no. Error %u.',0
  mtab      db 1,'End process',9,'Del',0
            db 2,'End process tree',9,'Shift+Del',0
            db 3,'Open file location',9,'Enter',0, 0
            db 10h,'Priority: high',9,'Ctrl+1',0
            db 11h,'Priority: above normal',9,'Ctrl+2',0
            db 12h,'Priority: normal',9,'Ctrl+3',0
            db 13h,'Priority: below normal',9,'Ctrl+4',0
            db 14h,'Priority: idle',9,'Ctrl+5',0, 0
            db 20h,'Always on top',9,'Ctrl+T',0
            db 21h,'Pause',9,'Space',0, 0FFh
  colnames  db 'Name',0,0,0,0, 'PID',0,0,0,0,0, 'CPU %',0,0,0, 'Memory',0,0
            db 'Private',0, 'Threads',0, 'Handles',0
  colw      db 77,21,21,32,32,21,24     ; column widths in thirds of a pixel at 96 dpi
  fieldmap  db 50h,R_PID, 58h,R_PPID, 90h,R_WS, 0C8h,R_PRIV, 20h,R_CREATE
  align 2
  w_idle    du 'System Idle Process'    ; no terminator. names are length-counted here
  w_intr    du 'Interrupts'
  w_select  du '/select,"'
  w_runas   du 'runas',0
  w_explorer du 'explorer.exe',0
  intervals dw 250,500,1000,2000,5000
  align 4
  priclass  dd 80h,8000h,20h,4000h,40h   ; high, above normal, normal, below normal, idle

; the window. a dialog template: windows builds it, picks the font, scales it
; for your dpi and runs the message loop. sizes are in dialog units
  align 4
dlgtpl:
  dd WS_OVERLAPPEDWINDOW+WS_VISIBLE+DS_SETFONT+DS_CENTER, WS_EX_APPWINDOW
  dw 1, 0,0,440,310, 0,0
  du 'tm',0
  dw 9
  du 'Segoe UI',0
  align 4
  dd WS_CHILD+WS_VISIBLE+WS_TABSTOP+LVS_REPORT+LVS_OWNERDATA+LVS_SINGLESEL+LVS_SHOWSELALWAYS, 0
  dw 0,0,440,310, 100
  du 'SysListView32',0
  dw 0,0

; imports, by hand. fasm's macro writes every table twice and windows only
; reads one of them, so we write the one it reads
macro iat [f]
{ forward
   f dq RVA _#f
  common
   dq 0 }
macro names [f]
{ forward
   align 2
   _#f dw 0
   db `f,0 }

K32 equ ExitProcess,GetSystemTimes,GlobalMemoryStatusEx,CompareStringOrdinal,CloseHandle,\
        OpenProcess,TerminateProcess,SetPriorityClass,QueryFullProcessImageNameW
U32 equ DialogBoxIndirectParamW,EndDialog,GetDlgItem,SendMessageW,SetWindowLongPtrW,\
        SetWindowTextA,SetWindowPos,SetTimer,InvalidateRect,MessageBoxA,wsprintfA,\
        GetKeyState,GetDpiForWindow,SetProcessDPIAware,\
        CreatePopupMenu,AppendMenuA,TrackPopupMenu,DestroyMenu,GetCursorPos
CC  equ InitCommonControls
SH  equ ShellExecuteW
NT  equ NtQuerySystemInformation,RtlAdjustPrivilege

  align 4
  data import
    dd 0,0,0,RVA n_k32,RVA i_k32
    dd 0,0,0,RVA n_u32,RVA i_u32
    dd 0,0,0,RVA n_cc,RVA i_cc
    dd 0,0,0,RVA n_sh,RVA i_sh
    dd 0,0,0,RVA n_nt,RVA i_nt
    dd 0,0,0,0,0
  end data
  align 8
  i_k32:
  match list,K32 { iat list }
  i_u32:
  match list,U32 { iat list }
  i_cc:
  match list,CC { iat list }
  i_sh:
  match list,SH { iat list }
  i_nt:
  match list,NT { iat list }
  match list,K32 { names list }
  match list,U32 { names list }
  match list,CC { names list }
  match list,SH { names list }
  match list,NT { names list }
  n_k32 db 'KERNEL32.DLL',0
  n_u32 db 'USER32.DLL',0
  n_cc  db 'COMCTL32.DLL',0
  n_sh  db 'SHELL32.DLL',0
  n_nt  db 'NTDLL.DLL',0

; a manifest, so we get the common controls from this century. trimmed to the
; one thing we need from it. dpi awareness is a function call instead, it's shorter
  align 4
  data resource
    directory RT_MANIFEST,manifests
    resource manifests,1,LANG_NEUTRAL,manifest
    resdata manifest
      db '<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">'
      db '<dependency><dependentAssembly><assemblyIdentity type="win32" '
      db 'name="Microsoft.Windows.Common-Controls" version="6.0.0.0" processorArchitecture="*" '
      db 'publicKeyToken="6595b64144ccf1df" language="*"/></dependentAssembly></dependency></assembly>'
    endres
  end data

; the variables. rbx points at "base", so each of these is [rbx+o_name].
; the busy ones sit in the first 128 bytes, where an address fits in one byte
virtual at 0
  o_hdlg     dq ?
  o_hlv      dq ?
  o_cur      dq ?
  o_prev     dq ?
  o_lastTot  dq ?
  o_lastIdl  dq ?
  o_dTot     dq ?
  o_selPid   dq ?
  o_thr      dq ?
  o_sysCpu   dd ?
  o_count    dd ?
  o_pcount   dd ?
  o_sortCol  dd ?
  o_sortDir  dd ?
  o_ivIdx    dd ?
  o_paused   dd ?
  o_iconic   dd ?
  o_busy     dd ?
  o_firstRun dd ?
  o_dpi      dd ?
  o_elevated db ?
  o_ontop    db ?
  align 8
  label o_tmp
             rb 96               ; scratch for whatever struct windows wants this minute
  label o_buf
             rb 1024
  label o_name
             rw 264
  label o_path
             rw 1024
  label o_args
             rw 1040
  o_idx      rd MAXP
  o_kmark    rb MAXP
  label o_recsA
             rb MAXP*RECSZ
  label o_recsB
             rb MAXP*RECSZ
  label o_cpus
             rb 48*256
  label o_snap
             rb SNAPSZ
  o_end:
end virtual

section '.bss' readable writeable
  base      rb o_end
