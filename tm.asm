; tm.asm - a task manager that fits on a floppy disk. about three hundred times over.
;
; the one that ships with windows eats 60 megs of ram to show you a list of
; things eating ram. this one is a few kilobytes of x64 assembly, because some
; of us still remember what a byte costs.
;
; build: fasm tm.asm tm.exe   (no linker, no runtime, no npm install, no nonsense)
;
; this file is the front door: window, message loop. the rest lives in
; snapshot.inc, list.inc, actions.inc and data.inc. five files. not fifty.
; we are splitting code, not founding a microservices startup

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
        mov     dword [ncm],504         ; cbSize, set here so the buffer costs 0 bytes on disk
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
        ; coming back from the taskbar: refresh right now instead of showing
        ; numbers from before you left. cpu % comes out as the average over
        ; the whole time we were down there, which is the honest answer anyway
        mov     eax,[iconic]
        xor     ecx,ecx
        cmp     [wparam],SIZE_MINIMIZED
        sete    cl
        mov     [iconic],ecx
        test    eax,eax
        jz      @f
        test    ecx,ecx
        jnz     @f
        call    Refresh
    @@:
        xor     eax,eax
        jmp     .finish

  .wmtimer:
        cmp     [busy],0                ; a dialog is up. don't yank the data out from under it
        jne     @f
        cmp     [iconic],0              ; minimized. nobody's looking, so we don't do the work.
        jne     @f                      ; zero cpu in the background. novel concept, apparently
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

include 'snapshot.inc'
include 'list.inc'
include 'actions.inc'

include 'data.inc'
