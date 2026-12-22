; tm.asm - a task manager that fits on a floppy disk. about three hundred times over.
;
; the one that ships with windows eats 60 megs of ram to show you a list of
; things eating ram. this one is a few kilobytes of x64 assembly, because some
; of us still remember what a byte costs.
;
; build: fasm tm.asm tm.exe   (no linker, no runtime, no npm install, no nonsense)

format PE64 GUI 5.0
entry start

include 'win64wx.inc'

MAXP      = 4096        ; if you have more processes than this, you have bigger problems
RECSZ     = 96          ; one process record. every field is a qword so sorting stays dumb and fast

; record layout. sort column N lives at offset 8+N*8, which is not a coincidence
R_NAME    = 0           ; pointer into the snapshot buffer. not copied, we're not made of memory
R_LEN     = 8           ; name length in chars, since windows can't commit to null terminators
R_PID     = 16
R_CPU     = 24          ; percent times ten. floats are for people with an fpu to spare
R_WS      = 32
R_PRIV    = 40
R_THR     = 48
R_HND     = 56
R_TIME    = 64          ; kernel + user time, 100ns ticks
R_CREATE  = 72          ; create time. pids get recycled, this tells them apart
R_PPID    = 80
R_AGE     = 88          ; refreshes since we first saw it

NCOLS     = 7

LVS_EX_DOUBLEBUFFER = 10000h
HDF_SORTUP          = 400h
HDF_SORTDOWN        = 200h
RT_MANIFEST         = 24
TOKEN_ADJUSTPRIV    = 20h
LVM_GETHEADER       = 101Fh
PROCESS_TERM        = 1
PROCESS_SETINFO     = 200h
PROCESS_QUERY_LIMITED = 1000h

section '.text' code readable executable

start:
        sub     rsp,8                   ; windows hands us a crooked stack. straighten it

        invoke  GetModuleHandleW,0
        mov     [wc.hInstance],rax

        ; ask windows for SeDebugPrivilege. it only says yes if we're elevated, which
        ; makes it a free "are we admin" check. no manifest begging, no uac popup
        ; on launch. if windows says no, we're a peasant and we carry on anyway
        invoke  GetCurrentProcess
        invoke  OpenProcessToken,rax,TOKEN_ADJUSTPRIV,htoken
        test    eax,eax
        jz      .peasant
        invoke  AdjustTokenPrivileges,[htoken],FALSE,tokpriv,0,0,0
        mov     ebx,eax
        invoke  GetLastError            ; it returns "success" and then sets an error. classic
        test    ebx,ebx
        jz      .closetok
        test    eax,eax
        jnz     .closetok
        mov     [elevated],1
  .closetok:
        invoke  CloseHandle,[htoken]
  .peasant:

        invoke  InitCommonControlsEx,icc
        invoke  VirtualAlloc,0,[snapsize],MEM_COMMIT+MEM_RESERVE,PAGE_READWRITE
        mov     [snapbuf],rax

        ; the system dpi, so this thing isn't the size of a postage stamp on a 4k screen
        invoke  GetDpiForSystem
        mov     [dpi],eax

        ; borrow the font windows uses for message boxes. the listview default is
        ; the bold 1993 system font and nobody deserves that
        invoke  SystemParametersInfoW,SPI_GETNONCLIENTMETRICS,504,ncm,0
        invoke  CreateFontIndirectW,ncm+408
        mov     [hfont],rax

        invoke  LoadIconW,0,IDI_APPLICATION
        mov     [wc.hIcon],rax
        mov     [wc.hIconSm],rax
        invoke  LoadCursorW,0,IDC_ARROW
        mov     [wc.hCursor],rax
        invoke  RegisterClassExW,wc

        mov     eax,780
        call    scale
        mov     r12d,eax
        mov     eax,620
        call    scale
        mov     r13d,eax
        invoke  CreateWindowExW,0,_class,_class,WS_OVERLAPPEDWINDOW+WS_VISIBLE,\
                                CW_USEDEFAULT,CW_USEDEFAULT,r12,r13,0,0,[wc.hInstance],0

  .msgloop:
        invoke  GetMessageW,msg,0,0,0
        test    eax,eax
        jz      .bye
        cmp     eax,-1
        je      .bye
        invoke  TranslateMessage,msg
        invoke  DispatchMessageW,msg
        jmp     .msgloop
  .bye:
        invoke  ExitProcess,[msg.wParam]

; eax = pixels at 96 dpi, returns pixels at whatever dpi you paid for
scale:
        imul    eax,[dpi]
        xor     edx,edx
        mov     ecx,96
        div     ecx
        ret

proc WindowProc uses rbx rsi rdi r12, hwnd,wmsg,wparam,lparam
        mov     [hwnd],rcx
        mov     [wmsg],rdx
        mov     [wparam],r8
        mov     [lparam],r9
        cmp     edx,WM_CREATE
        je      .wmcreate
        cmp     edx,WM_SIZE
        je      .wmsize
        cmp     edx,WM_TIMER
        je      .wmtimer
        cmp     edx,WM_NOTIFY
        je      .wmnotify
        cmp     edx,WM_SETFOCUS
        je      .wmsetfocus
        cmp     edx,WM_CONTEXTMENU
        je      .wmcontext
        cmp     edx,WM_DESTROY
        je      .wmdestroy
  .defwndproc:
        invoke  DefWindowProcW,[hwnd],[wmsg],[wparam],[lparam]
        jmp     .finish

  .wmcreate:
        mov     rax,[hwnd]
        mov     [hwndMain],rax
        ; owner-data listview. it stores nothing and asks us for each cell when it
        ; actually needs to draw it. a list that doesn't hoard. imagine that
        invoke  CreateWindowExW,0,_lvclass,0,\
                WS_CHILD+WS_VISIBLE+LVS_REPORT+LVS_OWNERDATA+LVS_SINGLESEL+LVS_SHOWSELALWAYS,\
                0,0,0,0,[hwnd],100,[wc.hInstance],0
        mov     [hlv],rax
        invoke  SendMessageW,[hlv],WM_SETFONT,[hfont],0
        invoke  SendMessageW,[hlv],LVM_SETEXTENDEDLISTVIEWSTYLE,0,\
                LVS_EX_FULLROWSELECT+LVS_EX_DOUBLEBUFFER+LVS_EX_HEADERDRAGDROP
        xor     ebx,ebx
    .addcol:
        mov     dword [lvc],LVCF_FMT+LVCF_WIDTH+LVCF_TEXT
        xor     eax,eax
        test    ebx,ebx
        setnz   al                      ; numbers go on the right, like civilized people agreed
        mov     [lvc+4],eax
        mov     eax,[colw+rbx*4]
        call    scale
        mov     [lvc+8],eax
        mov     rax,[colname+rbx*8]
        mov     [lvc+16],rax
        invoke  SendMessageW,[hlv],LVM_INSERTCOLUMNW,rbx,lvc
        inc     ebx
        cmp     ebx,NCOLS
        jb      .addcol

        ; right-click menu. built once, kept forever, like menus used to be
        invoke  CreatePopupMenu
        mov     [hpri],rax
        xor     ebx,ebx
    .addpri:
        lea     r8,[rbx+10]
        mov     r9,[priname+rbx*8]
        invoke  AppendMenuW,[hpri],MF_STRING,r8,r9
        inc     ebx
        cmp     ebx,5
        jb      .addpri
        invoke  CreatePopupMenu
        mov     [hmenu],rax
        invoke  AppendMenuW,[hmenu],MF_STRING,1,_mKill
        invoke  AppendMenuW,[hmenu],MF_STRING,2,_mTree
        invoke  AppendMenuW,[hmenu],MF_SEPARATOR,0,0
        invoke  AppendMenuW,[hmenu],MF_STRING,3,_mOpen
        invoke  AppendMenuW,[hmenu],MF_POPUP,[hpri],_mPri
        invoke  AppendMenuW,[hmenu],MF_SEPARATOR,0,0
        invoke  AppendMenuW,[hmenu],MF_STRING,4,_mTop
        cmp     [elevated],0
        jne     @f
        invoke  AppendMenuW,[hmenu],MF_STRING,5,_mAdmin
    @@:
        call    SetArrows
        call    Refresh
        call    Retimer
        xor     eax,eax
        jmp     .finish

  .wmsize:
        mov     rax,[lparam]
        movzx   r12d,ax
        shr     eax,16
        movzx   ebx,ax
        invoke  MoveWindow,[hlv],0,0,r12,rbx,TRUE
        xor     eax,eax
        jmp     .finish

  .wmtimer:
        cmp     [busy],0                ; a dialog is up. don't yank the data out from under it
        jne     @f
        call    Refresh
    @@:
        xor     eax,eax
        jmp     .finish

  .wmcontext:
        invoke  GetCursorPos,pt
        mov     r8d,dword [pt]
        mov     r9d,dword [pt+4]
        invoke  TrackPopupMenu,[hmenu],TPM_RETURNCMD+TPM_RIGHTBUTTON,r8,r9,0,[hwnd],0
        mov     ecx,eax
        call    DoCommand
        xor     eax,eax
        jmp     .finish

  .wmsetfocus:
        invoke  SetFocus,[hlv]
        xor     eax,eax
        jmp     .finish

  .wmnotify:
        mov     rbx,[lparam]
        mov     eax,[rbx+16]
        cmp     eax,LVN_GETDISPINFOW
        jne     @f
        mov     rcx,rbx
        call    OnDispInfo
        xor     eax,eax
        jmp     .finish
    @@:
        cmp     eax,LVN_COLUMNCLICK
        jne     @f
        mov     ecx,[rbx+28]
        call    OnColumn
        xor     eax,eax
        jmp     .finish
    @@:
        cmp     eax,NM_CUSTOMDRAW
        jne     @f
        mov     rcx,rbx
        call    OnCustomDraw
        jmp     .finish
    @@:
        cmp     eax,LVN_ODFINDITEMW
        jne     @f
        mov     rcx,rbx
        call    OnFind
        jmp     .finish
    @@:
        cmp     eax,LVN_KEYDOWN
        jne     @f
        movzx   ecx,word [rbx+24]
        call    OnKey
    @@:
        xor     eax,eax
        jmp     .finish

  .wmdestroy:
        invoke  PostQuitMessage,0
        xor     eax,eax
  .finish:
        ret
endp

; take a fresh snapshot of every process on the box. one syscall. ONE.
; the toolhelp-and-openprocess-each-one crowd can stop reading here
proc Refresh uses rbx rsi rdi r12 r13 r14 r15
  locals
    retlen dq ?
    idle   dq ?
    kern   dq ?
    user   dq ?
  endl
  .query:
        invoke  NtQuerySystemInformation,5,[snapbuf],[snapsize],addr retlen
        cmp     eax,0C0000004h          ; STATUS_INFO_LENGTH_MISMATCH. someone opened chrome
        jne     .gotit
        invoke  VirtualFree,[snapbuf],0,MEM_RELEASE
        mov     rax,[retlen]
        add     rax,10000h              ; plus some slack, processes breed while we wait
        mov     [snapsize],rax
        invoke  VirtualAlloc,0,rax,MEM_COMMIT+MEM_RESERVE,PAGE_READWRITE
        mov     [snapbuf],rax
        jmp     .query
  .gotit:
        test    eax,eax
        jnz     .out

        ; whole-system cpu. kernel time includes idle time, because of course it does
        invoke  GetSystemTimes,addr idle,addr kern,addr user
        mov     rax,[kern]
        add     rax,[user]
        mov     rcx,rax
        sub     rcx,[lastTotal]
        mov     [lastTotal],rax
        mov     rax,[idle]
        mov     r8,rax
        sub     r8,[lastIdle]
        mov     [lastIdle],rax
        test    rcx,rcx
        jnz     @f
        inc     rcx                     ; no dividing by zero on my watch
    @@:
        mov     [dTotal],rcx
        mov     rax,rcx
        sub     rax,r8
        imul    rax,rax,1000
        xor     edx,edx
        div     rcx
        mov     [sysCpu],rax

        call    SaveSel

        ; double buffer the records. last round's numbers become "prev" so we can diff
        mov     rax,[cur]
        mov     rdx,[prev]
        mov     [cur],rdx
        mov     [prev],rax
        mov     eax,[count]
        mov     [prevCount],eax

        mov     rsi,[snapbuf]
        mov     rdi,[cur]
        xor     r12d,r12d               ; process count
        xor     r14d,r14d               ; thread count
  .walk:
        ; offsets below are SYSTEM_PROCESS_INFORMATION on x64. "undocumented",
        ; and also unchanged since vista. i'll take my chances
        movzx   eax,word [rsi+38h]
        shr     eax,1
        mov     [rdi+R_LEN],rax
        mov     rax,[rsi+40h]
        test    rax,rax
        jnz     @f
        lea     rax,[_idle]             ; pid 0 has no name. the kernel is too cool for one
        mov     qword [rdi+R_LEN],19
    @@:
        mov     [rdi+R_NAME],rax
        mov     rax,[rsi+50h]
        mov     [rdi+R_PID],rax
        mov     rax,[rsi+58h]
        mov     [rdi+R_PPID],rax
        mov     rax,[rsi+90h]
        mov     [rdi+R_WS],rax
        mov     rax,[rsi+0C8h]
        mov     [rdi+R_PRIV],rax
        mov     eax,[rsi+4]
        mov     [rdi+R_THR],rax
        add     r14,rax
        mov     eax,[rsi+60h]
        mov     [rdi+R_HND],rax
        mov     rax,[rsi+28h]
        add     rax,[rsi+30h]
        mov     [rdi+R_TIME],rax
        mov     rbx,[rsi+20h]
        mov     [rdi+R_CREATE],rbx

        ; find this one in the last snapshot. linear scan, n squared, a few hundred
        ; squared is still nothing. put the hash table textbook down
        mov     r8,[prev]
        mov     ecx,[prevCount]
        mov     rdx,[rdi+R_PID]
        xor     r9d,r9d                 ; cpu ticks used since last time
        xor     r10d,r10d               ; age
    .find:
        test    ecx,ecx
        jz      .notfound
        cmp     [r8+R_PID],rdx
        jne     .next
        cmp     [r8+R_CREATE],rbx
        jne     .next
        mov     r9,rax
        sub     r9,[r8+R_TIME]
        mov     r10,[r8+R_AGE]
        inc     r10
        jmp     .found
    .next:
        add     r8,RECSZ
        dec     ecx
        jmp     .find
    .notfound:
        cmp     [firstRun],0
        je      .found
        mov     r10d,99                 ; first snapshot: everybody is old news
    .found:
        mov     [rdi+R_AGE],r10
        mov     rax,r9
        imul    rax,rax,1000
        xor     edx,edx
        div     [dTotal]
        mov     [rdi+R_CPU],rax

        inc     r12d
        add     rdi,RECSZ
        cmp     r12d,MAXP
        jae     .walked
        mov     eax,[rsi]               ; NextEntryOffset. zero means we're done
        test    eax,eax
        jz      .walked
        add     rsi,rax
        jmp     .walk
  .walked:
        mov     [count],r12d
        mov     [totThreads],r14
        mov     [firstRun],0

        call    SortIdx
        invoke  SendMessageW,[hlv],LVM_SETITEMCOUNT,r12,LVSICF_NOINVALIDATEALL+LVSICF_NOSCROLL
        invoke  InvalidateRect,[hlv],0,FALSE
        call    RestoreSel
        call    UpdateTitle
  .out:
        ret
endp

; returns rax = record of the selected row, or 0 if nothing is selected
proc GetSelRec
        invoke  SendMessageW,[hlv],LVM_GETNEXTITEM,-1,LVNI_SELECTED
        cmp     eax,[count]             ; also catches -1, unsigned math is a gift
        jae     .none
        mov     eax,eax
        mov     eax,[idx+rax*4]
        imul    rax,rax,RECSZ
        add     rax,[cur]
        ret
  .none:
        xor     eax,eax
        ret
endp

; the list only knows row numbers. rows move when things re-sort, so remember
; who was selected by pid, not by position. otherwise the highlight wanders
; off like a toddler at a mall
proc SaveSel
        mov     [selPid],-1
        call    GetSelRec
        test    rax,rax
        jz      .out
        mov     rax,[rax+R_PID]
        mov     [selPid],rax
  .out:
        ret
endp

proc RestoreSel uses rbx rsi
        mov     rdx,[selPid]
        cmp     rdx,-1
        je      .out
        xor     ebx,ebx
        mov     rsi,[cur]
  .scan:
        cmp     ebx,[count]
        jae     .out                    ; it died. we don't select ghosts
        mov     eax,[idx+rbx*4]
        imul    rax,rax,RECSZ
        cmp     [rsi+rax+R_PID],rdx
        je      .hit
        inc     ebx
        jmp     .scan
  .hit:
        invoke  SendMessageW,[hlv],LVM_GETNEXTITEM,-1,LVNI_SELECTED
        cmp     eax,ebx
        je      .out                    ; already there. leave it alone
        mov     dword [lvi+16],LVIS_SELECTED+LVIS_FOCUSED
        mov     dword [lvi+12],0
        invoke  SendMessageW,[hlv],LVM_SETITEMSTATE,-1,lvi
        mov     dword [lvi+12],LVIS_SELECTED+LVIS_FOCUSED
        invoke  SendMessageW,[hlv],LVM_SETITEMSTATE,rbx,lvi
  .out:
        ret
endp

; insertion sort on an index array. yes, insertion sort. it's stable, it's
; twelve instructions, and n is a few hundred. quicksort is not a personality
proc SortIdx uses rbx r12 r13 r14 r15
        xor     eax,eax
  .fill:
        cmp     eax,[count]
        jae     .filled
        mov     [idx+rax*4],eax
        inc     eax
        jmp     .fill
  .filled:
        mov     r12d,1
  .outer:
        cmp     r12d,[count]
        jae     .done
        mov     r13d,[idx+r12*4]
        mov     r14d,r12d
  .inner:
        test    r14d,r14d
        jz      .place
        mov     r15d,[idx+r14*4-4]
        mov     ecx,r15d
        mov     edx,r13d
        call    Compare
        cmp     eax,0
        jle     .place
        mov     [idx+r14*4],r15d
        dec     r14d
        jmp     .inner
  .place:
        mov     [idx+r14*4],r13d
        inc     r12d
        jmp     .outer
  .done:
        ret
endp

; ecx, edx = record numbers. eax < 0 if ecx sorts first, > 0 if edx does
proc Compare uses rsi rdi
        mov     eax,ecx
        imul    rax,rax,RECSZ
        mov     rsi,[cur]
        add     rsi,rax
        mov     eax,edx
        imul    rax,rax,RECSZ
        mov     rdi,[cur]
        add     rdi,rax
        mov     eax,[sortCol]
        test    eax,eax
        jnz     .num
        invoke  CompareStringOrdinal,qword [rsi+R_NAME],qword [rsi+R_LEN],qword [rdi+R_NAME],qword [rdi+R_LEN],TRUE
        sub     eax,2                   ; 1/2/3 becomes -1/0/1. thanks for the api design, guys
        jmp     .dir
  .num:
        mov     rdx,[rsi+rax*8+8]
        mov     r8,[rdi+rax*8+8]
        xor     eax,eax
        cmp     rdx,r8
        je      .dir
        mov     eax,1
        ja      .dir
        mov     eax,-1
  .dir:
        imul    eax,[sortDir]
        ret
endp

; click a header: sort by it. click it again: flip it. groundbreaking ux
proc OnColumn
        cmp     ecx,[sortCol]
        jne     .new
        neg     [sortDir]
        jmp     .go
  .new:
        mov     [sortCol],ecx
        mov     [sortDir],-1            ; numbers: biggest first, that's what you're hunting
        test    ecx,ecx
        jnz     .go
        mov     [sortDir],1             ; names: a to z, as god and the alphabet intended
  .go:
        call    SaveSel
        call    SortIdx
        call    SetArrows
        invoke  InvalidateRect,[hlv],0,FALSE
        call    RestoreSel
        ret
endp

; little arrows on the sorted column header
proc SetArrows uses rbx rsi
        invoke  SendMessageW,[hlv],LVM_GETHEADER,0,0
        mov     rsi,rax
        xor     ebx,ebx
  .each:
        mov     dword [hdi],HDI_FORMAT
        xor     eax,eax
        test    ebx,ebx
        setnz   al                      ; HDF_RIGHT is 1, HDF_LEFT is 0. handy
        or      eax,HDF_STRING
        cmp     ebx,[sortCol]
        jne     .set
        or      eax,HDF_SORTDOWN
        cmp     [sortDir],0
        jl      .set
        xor     eax,HDF_SORTDOWN+HDF_SORTUP
  .set:
        mov     [hdi+28],eax
        invoke  SendMessageW,rsi,HDM_SETITEMW,rbx,hdi
        inc     ebx
        cmp     ebx,NCOLS
        jb      .each
        ret
endp

; the listview wants text for one cell. format it into its buffer and go away
proc OnDispInfo uses rbx rsi rdi
        mov     rbx,rcx
        test    dword [rbx+24],LVIF_TEXT
        jz      .out
        mov     eax,[rbx+28]
        cmp     eax,[count]
        jae     .out
        mov     eax,[idx+rax*4]
        imul    rax,rax,RECSZ
        mov     rsi,[cur]
        add     rsi,rax
        mov     rdi,[rbx+48]
        mov     eax,[rbx+32]
        test    eax,eax
        jnz     .number
        mov     r8,[rsi+R_LEN]
        inc     r8
        movsxd  rax,dword [rbx+56]
        cmp     r8,rax
        jbe     @f
        mov     r8,rax
    @@:
        invoke  lstrcpynW,rdi,qword [rsi+R_NAME],r8
        jmp     .out
  .number:
        mov     r8,[rsi+rax*8+8]
        cmp     eax,2
        je      .tenths
        cmp     eax,3
        jb      .plain
        cmp     eax,4
        ja      .plain
        ; bytes to tenths of a megabyte. megabyte meaning 1048576, fight me
        imul    r8,r8,10
        shr     r8,20
        mov     rax,r8
        xor     edx,edx
        mov     ecx,10
        div     rcx
        mov     r8,rax
        mov     r9,rdx
        invoke  wsprintfW,rdi,_fmtMB,r8,r9
        jmp     .out
  .tenths:
        mov     rax,r8
        xor     edx,edx
        mov     ecx,10
        div     rcx
        mov     r8,rax
        mov     r9,rdx
        invoke  wsprintfW,rdi,_fmtDec,r8,r9
        jmp     .out
  .plain:
        invoke  wsprintfW,rdi,_fmtU,r8
  .out:
        ret
endp

; row colors. rcx = NMLVCUSTOMDRAW. new processes get mint green for a few
; seconds so you can catch whatever just snuck in. busy ones go orange, hotter
; the busier. you'd think a 60 meg task manager could manage this. it can't
proc OnCustomDraw
        mov     eax,[rcx+24]
        cmp     eax,CDDS_PREPAINT
        jne     @f
        mov     eax,CDRF_NOTIFYITEMDRAW
        ret
    @@:
        cmp     eax,CDDS_ITEMPREPAINT
        jne     .default
        mov     rax,[rcx+56]
        cmp     eax,[count]
        jae     .default
        mov     eax,eax
        mov     eax,[idx+rax*4]
        imul    rax,rax,RECSZ
        add     rax,[cur]
        cmp     qword [rax+R_AGE],3
        jae     .heat
        mov     dword [rcx+84],0C8F0C8h ; mint. colorref is BGR because of course it is
        jmp     .colored
  .heat:
        cmp     qword [rax+R_PID],0     ; the idle process is "busy" being idle. not hot
        je      .default
        mov     r8,[rax+R_CPU]
        cmp     r8,10                   ; under 1% isn't worth a crayon
        jb      .default
        cmp     r8,300
        jbe     @f
        mov     r8d,300                 ; 30% and up is full orange. it's on fire, we get it
    @@:
        mov     r9d,300
        mov     eax,r8d
        imul    eax,eax,90
        xor     edx,edx
        div     r9d
        mov     r10d,255
        sub     r10d,eax                ; green fades a little
        mov     eax,r8d
        imul    eax,eax,200
        xor     edx,edx
        div     r9d
        mov     r11d,255
        sub     r11d,eax                ; blue fades a lot. white to orange
        shl     r11d,16
        shl     r10d,8
        or      r11d,r10d
        or      r11d,0FFh
        mov     [rcx+84],r11d
  .colored:
        mov     eax,CDRF_NEWFONT
        ret
  .default:
        xor     eax,eax
        ret
endp

; type a name and the list jumps to it. the listview does the typing part,
; we just have to answer "where's the row starting with this". rcx = NMLVFINDITEMW
proc OnFind uses rbx rsi rdi r12 r13
        mov     rbx,rcx
        test    dword [rbx+32],LVFI_STRING+LVFI_PARTIAL
        jz      .none
        mov     rsi,[rbx+40]
        movsxd  r13,dword [rbx+24]      ; where to start looking
        invoke  lstrlenW,rsi
        mov     r12,rax
        test    r12,r12
        jz      .none
        xor     edi,edi
  .next:
        cmp     edi,[count]
        jae     .none
        mov     eax,r13d
        add     eax,edi
        xor     edx,edx
        div     [count]                 ; wrap around the end. the listview expects it
        mov     ebx,edx
        mov     eax,[idx+rbx*4]
        imul    rax,rax,RECSZ
        add     rax,[cur]
        cmp     [rax+R_LEN],r12
        jb      .skip
        invoke  CompareStringOrdinal,qword [rax+R_NAME],r12,rsi,r12,TRUE
        cmp     eax,2
        jne     .skip
        mov     eax,ebx
        ret
  .skip:
        inc     edi
        jmp     .next
  .none:
        mov     rax,-1
        ret
endp

; keyboard. ecx = virtual key
proc OnKey
        cmp     ecx,VK_DELETE
        je      .del
        cmp     ecx,VK_SPACE
        je      .pause
        cmp     ecx,VK_F5
        je      .refresh
        cmp     ecx,VK_ADD
        je      .faster
        cmp     ecx,0BBh                ; VK_OEM_PLUS, the = key wearing a hat
        je      .faster
        cmp     ecx,VK_SUBTRACT
        je      .slower
        cmp     ecx,0BDh                ; VK_OEM_MINUS
        je      .slower
        ret
  .del:
        invoke  GetKeyState,VK_SHIFT
        xor     ecx,ecx
        test    ax,ax                   ; high bit = shift is down. shift means "the whole family"
        jns     @f
        inc     ecx
    @@:
        call    Kill
        ret
  .pause:
        xor     [paused],1
        call    Retimer
        call    UpdateTitle
        ret
  .refresh:
        call    Refresh
        ret
  .faster:
        cmp     [ivIdx],0
        je      .out
        dec     [ivIdx]
        jmp     .retime
  .slower:
        cmp     [ivIdx],4
        je      .out
        inc     [ivIdx]
  .retime:
        call    Retimer
        call    UpdateTitle
  .out:
        ret
endp

; (re)arm the refresh timer, or kill it if we're paused
proc Retimer
        cmp     [paused],0
        jne     .stop
        mov     eax,[ivIdx]
        mov     r8d,[intervals+rax*4]
        invoke  SetTimer,[hwndMain],1,r8,0
        ret
  .stop:
        invoke  KillTimer,[hwndMain],1
        ret
endp

; the title bar is our status bar. a whole extra control? in this economy?
proc UpdateTitle uses rbx
        invoke  GlobalMemoryStatusEx,memst
        mov     rax,[sysCpu]
        xor     edx,edx
        mov     ecx,10
        div     rcx
        mov     [t_cpuI],rax
        mov     [t_cpuF],rdx
        mov     rax,[memst+8]
        sub     rax,[memst+16]
        lea     rbx,[t_usedI]
        call    .gb
        mov     rax,[memst+8]
        lea     rbx,[t_totI]
        call    .gb
        mov     eax,[ivIdx]
        mov     eax,[intervals+rax*4]
        mov     [t_ms],rax
        lea     rax,[_empty]
        cmp     [paused],0
        je      @f
        lea     rax,[_paused]
    @@:
        mov     [t_pause],rax
        lea     rax,[_empty]
        cmp     [elevated],0
        je      @f
        lea     rax,[_admin]
    @@:
        mov     [t_admin],rax
        mov     eax,[count]
        mov     [t_procs],rax
        invoke  wsprintfW,titlebuf,_fmtTitle,[t_cpuI],[t_cpuF],[t_usedI],[t_usedF],\
                [t_totI],[t_totF],[t_procs],[totThreads],[t_ms],[t_pause],[t_admin]
        invoke  SetWindowTextW,[hwndMain],titlebuf
        ret
  .gb:  ; rax = bytes -> [rbx] = whole gb, [rbx+8] = tenths
        shr     rax,20
        imul    rax,rax,10
        shr     rax,10
        xor     edx,edx
        mov     ecx,10
        div     rcx
        mov     [rbx],rax
        mov     [rbx+8],rdx
        retn
endp

; right-click menu commands land here. ecx = menu id
proc DoCommand
        cmp     ecx,1
        jne     @f
        xor     ecx,ecx
        call    Kill
        ret
    @@:
        cmp     ecx,2
        jne     @f
        mov     ecx,1
        call    Kill
        ret
    @@:
        cmp     ecx,3
        jne     @f
        call    OpenLoc
        ret
    @@:
        cmp     ecx,4
        jne     @f
        call    ToggleTop
        ret
    @@:
        cmp     ecx,5
        jne     @f
        call    Relaunch
        ret
    @@:
        sub     ecx,10
        cmp     ecx,4
        ja      .out                    ; menu cancelled, or something we never put there
        call    SetPri
  .out:
        ret
endp

; end the selected process. ecx = 1 to also end everything it spawned
proc Kill uses rbx rsi rdi r12 r13 r14 r15
        mov     r12d,ecx
        mov     [busy],1
        call    GetSelRec
        test    rax,rax
        jz      .out
        mov     rsi,rax
        cmp     qword [rsi+R_PID],4
        ja      .ok
        invoke  MessageBoxW,[hwndMain],_msgNice,_class,MB_ICONINFORMATION
        jmp     .out
  .ok:
        mov     r8,[rsi+R_LEN]
        inc     r8
        cmp     r8,260
        jbe     @f
        mov     r8d,260
    @@:
        invoke  lstrcpynW,namebuf,qword [rsi+R_NAME],r8
        lea     rdx,[_fmtKill]
        test    r12d,r12d
        jz      @f
        lea     rdx,[_fmtTree]
    @@:
        invoke  wsprintfW,msgbuf,rdx,namebuf,qword [rsi+R_PID]
        invoke  MessageBoxW,[hwndMain],msgbuf,_class,MB_YESNO+MB_ICONWARNING+MB_DEFBUTTON2
        cmp     eax,IDYES
        jne     .out

        ; mark the victim
        lea     rdi,[kmark]
        mov     ecx,MAXP
        xor     eax,eax
        rep     stosb
        mov     rax,rsi
        sub     rax,[cur]
        xor     edx,edx
        mov     ecx,RECSZ
        div     rcx
        mov     byte [kmark+rax],1
        test    r12d,r12d
        jz      .killall

        ; tree mode: keep marking children of marked processes until nobody new
        ; shows up. a few passes over a few hundred rows. your cpu won't notice
  .pass:
        xor     r13d,r13d
        xor     ebx,ebx
  .pi:
        cmp     ebx,[count]
        jae     .pend
        cmp     byte [kmark+rbx],0
        jne     .pnext
        mov     eax,ebx
        imul    rax,rax,RECSZ
        mov     rdi,[cur]
        add     rdi,rax
        mov     r8,[rdi+R_PPID]
        mov     r9,[rdi+R_CREATE]
        xor     r14d,r14d
  .pj:
        cmp     r14d,[count]
        jae     .pnext
        cmp     byte [kmark+r14],0
        je      .pjn
        mov     eax,r14d
        imul    rax,rax,RECSZ
        add     rax,[cur]
        cmp     [rax+R_PID],r8
        jne     .pjn
        cmp     [rax+R_CREATE],r9       ; a "parent" younger than its kid is a recycled pid.
        ja      .pjn                    ; windows reuses them. we don't fall for it
        mov     byte [kmark+rbx],1
        mov     r13d,1
        jmp     .pnext
  .pjn:
        inc     r14d
        jmp     .pj
  .pnext:
        inc     ebx
        jmp     .pi
  .pend:
        test    r13d,r13d
        jnz     .pass

  .killall:
        xor     r15d,r15d               ; first error we hit, if any
        invoke  GetCurrentProcessId
        mov     r13d,eax
        xor     ebx,ebx
  .ki:
        cmp     ebx,[count]
        jae     .kdone
        cmp     byte [kmark+rbx],0
        je      .kn
        mov     eax,ebx
        imul    rax,rax,RECSZ
        add     rax,[cur]
        mov     rcx,[rax+R_PID]
        cmp     rcx,r13                 ; not ourselves. we have some dignity
        je      .kn
        call    KillPid
        test    eax,eax
        jz      .kn
        test    r15d,r15d
        jnz     .kn
        mov     r15d,eax
  .kn:
        inc     ebx
        jmp     .ki
  .kdone:
        test    r15d,r15d
        jz      @f
        mov     ecx,r15d
        call    Denied
    @@:
        mov     [busy],0
        call    Refresh
        ret
  .out:
        mov     [busy],0
        ret
endp

; rcx = pid. eax = 0 if it's dead now, otherwise the windows error code
proc KillPid uses rbx rsi
        mov     r8,rcx
        invoke  OpenProcess,PROCESS_TERM,FALSE,r8
        test    rax,rax
        jz      .err
        mov     rbx,rax
        invoke  TerminateProcess,rbx,1
        test    eax,eax
        jnz     .done
        invoke  GetLastError
        mov     esi,eax
        invoke  CloseHandle,rbx
        mov     eax,esi
        ret
  .done:
        invoke  CloseHandle,rbx
        xor     eax,eax
        ret
  .err:
        invoke  GetLastError
        ret
endp

; windows said no. ecx = error code. figure out what kind of no it was
proc Denied
        mov     [busy],1
        cmp     ecx,87                  ; ERROR_INVALID_PARAMETER: it already died. saved us the trouble
        je      .out
        cmp     ecx,5                   ; ERROR_ACCESS_DENIED
        jne     .other
        cmp     [elevated],0
        jne     .protected
        invoke  MessageBoxW,[hwndMain],_msgElevate,_class,MB_YESNO+MB_ICONQUESTION
        cmp     eax,IDYES
        jne     .out
        call    Relaunch
        jmp     .out
  .protected:
        invoke  MessageBoxW,[hwndMain],_msgProt,_class,MB_ICONERROR
        jmp     .out
  .other:
        mov     r8d,ecx
        invoke  wsprintfW,msgbuf,_fmtErr,r8
        invoke  MessageBoxW,[hwndMain],msgbuf,_class,MB_ICONERROR
  .out:
        mov     [busy],0
        ret
endp

; start a second copy of ourselves, elevated, then bow out. uac does the asking
proc Relaunch
        invoke  GetModuleFileNameW,0,pathbuf,1024
        invoke  ShellExecuteW,[hwndMain],_runas,pathbuf,0,0,SW_SHOWNORMAL
        cmp     rax,32
        jbe     .out                    ; they clicked no on uac. their call
        invoke  DestroyWindow,[hwndMain]
  .out:
        ret
endp

; pop an explorer window with the exe already selected
proc OpenLoc uses rbx rsi
        call    GetSelRec
        test    rax,rax
        jz      .out
        mov     r8,[rax+R_PID]
        invoke  OpenProcess,PROCESS_QUERY_LIMITED,FALSE,r8
        test    rax,rax
        jz      .fail
        mov     rbx,rax
        mov     [pathlen],1024
        invoke  QueryFullProcessImageNameW,rbx,0,pathbuf,pathlen
        test    eax,eax
        jnz     .gotpath
        invoke  GetLastError
        mov     esi,eax
        invoke  CloseHandle,rbx
        mov     ecx,esi
        call    Denied
        ret
  .gotpath:
        invoke  CloseHandle,rbx
        invoke  wsprintfW,argbuf,_fmtSelect,pathbuf
        invoke  ShellExecuteW,0,0,_explorer,argbuf,0,SW_SHOWNORMAL
        ret
  .fail:
        invoke  GetLastError
        mov     ecx,eax
        call    Denied
  .out:
        ret
endp

; ecx = 0..4, high to idle. no realtime. you don't want realtime. trust me
proc SetPri uses rbx rsi
        mov     ecx,ecx
        mov     esi,[priclass+rcx*4]
        call    GetSelRec
        test    rax,rax
        jz      .out
        mov     r8,[rax+R_PID]
        invoke  OpenProcess,PROCESS_SETINFO,FALSE,r8
        test    rax,rax
        jz      .fail
        mov     rbx,rax
        invoke  SetPriorityClass,rbx,rsi
        test    eax,eax
        jnz     .ok
        invoke  GetLastError
        mov     esi,eax
        invoke  CloseHandle,rbx
        mov     ecx,esi
        call    Denied
        ret
  .ok:
        invoke  CloseHandle,rbx
        ret
  .fail:
        invoke  GetLastError
        mov     ecx,eax
        call    Denied
  .out:
        ret
endp

proc ToggleTop
        xor     [ontop],1
        mov     rdx,HWND_NOTOPMOST
        cmp     [ontop],0
        je      @f
        mov     rdx,HWND_TOPMOST
    @@:
        invoke  SetWindowPos,[hwndMain],rdx,0,0,0,0,SWP_NOMOVE+SWP_NOSIZE
        mov     r8d,[ontop]
        shl     r8d,3                   ; 1 -> MF_CHECKED (8). bit twiddling, the lost art
        invoke  CheckMenuItem,[hmenu],4,r8
        ret
endp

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
  label memst
            dd 64
            rb 60
  label ncm
            dd 504
            rb 500

section '.bss' readable writeable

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
  ontop      dd ?
  pathlen    dd ?
  label pt
             rb 8
  count      dd ?
  prevCount  dd ?
  align 8
  msg        MSG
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

section '.idata' import data readable writeable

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

; a manifest, so we get the common controls from this century and windows
; stops blurring us on high dpi screens like it's doing us a favor
section '.rsrc' resource data readable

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
