; tm.asm - a task manager that fits on a floppy disk. about three hundred times over.
;
; the one that ships with windows eats 60 megs of ram to show you a list of
; things eating ram. this one is a few kilobytes of x64 assembly, because some
; of us still remember what a byte costs.
;
; build: fasm tm.asm tm.exe   (no linker, no runtime, no npm install, no nonsense)
;
; this file is the front door: the dialog and its message handler. the rest
; lives in snapshot.inc, list.inc, actions.inc and data.inc.
;
; house rules, because this thing is hand-packed:
;  - rbx points at our variables (see data.inc) the whole time. nobody touches it
;  - every call is set up by hand. the invoke macro is lovely and it's also fat
;  - the window is a dialog template. windows hands us the font, the dpi scaling
;    and the message loop for free, and free is our favorite price

format PE64 GUI 5.0 at 400000h
entry start

include 'win64a.inc'

MAXP      = 4096        ; if you have more processes than this, you have bigger problems
RECSZ     = 96          ; one process record. every field is a qword so sorting stays dumb
SNAPSZ    = 400000h     ; 4 MB for the kernel to write into. only the pages it touches cost ram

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

LVM_GETHEADER     = 101Fh
LVM_INSERTCOLUMNA = 101Bh
RT_MANIFEST       = 24
PROCESS_QUERY_LIMITED_INFORMATION = 1000h

section '.text' code readable executable

start:
        sub     rsp,40                  ; windows hands us a crooked stack. straighten it
        lea     rbx,[base]
        call    [SetProcessDPIAware]
        call    [InitCommonControls]
        mov     byte [rbx+o_sortCol],2  ; open sorted by cpu, because that's why you opened it
        or      dword [rbx+o_sortDir],-1
        mov     byte [rbx+o_ivIdx],2    ; once a second. a heartbeat, not a hummingbird
        mov     byte [rbx+o_firstRun],1
        lea     rax,[rbx+o_recsA]
        mov     [rbx+o_cur],rax
        lea     rax,[rbx+o_recsB]
        mov     [rbx+o_prev],rax

        ; ask for SeDebugPrivilege. windows only says yes if we're elevated, so
        ; the answer doubles as our "are we admin" check. no uac nag at launch
        mov     ecx,20
        mov     edx,1
        xor     r8d,r8d
        lea     r9,[rbx+o_tmp]
        call    [RtlAdjustPrivilege]
        test    eax,eax
        sete    [rbx+o_elevated]

        mov     ecx,400000h             ; hinstance is just where we got loaded. we know where
        lea     rdx,[dlgtpl]
        xor     r8d,r8d
        lea     r9,[DlgProc]
        and     qword [rsp+32],0
        call    [DialogBoxIndirectParamW]
        xor     ecx,ecx
        call    [ExitProcess]

; the dialog's message handler. windows calls this, so we save what it expects
; saved and point rbx at our stuff on the way in
DlgProc:
        push    rbx
        push    rsi
        push    rdi
        sub     rsp,64
        lea     rbx,[base]
        mov     [rbx+o_hdlg],rcx
        mov     rdi,r8                  ; wparam
        mov     rsi,r9                  ; lparam
        cmp     edx,WM_NOTIFY
        je      .notify
        cmp     edx,WM_TIMER
        je      .timer
        cmp     edx,WM_SIZE
        je      .size
        cmp     edx,WM_COMMAND
        je      .command
        cmp     edx,WM_CONTEXTMENU
        je      .menu
        cmp     edx,WM_INITDIALOG
        jne     .false

        mov     edx,100
        call    [GetDlgItem]
        mov     [rbx+o_hlv],rax
        mov     rcx,rax
        call    [GetDpiForWindow]
        mov     [rbx+o_dpi],eax
        mov     edx,LVM_SETEXTENDEDLISTVIEWSTYLE
        xor     r8d,r8d
        mov     r9d,LVS_EX_FULLROWSELECT+LVS_EX_HEADERDRAGDROP+10000h  ; + double buffer
        call    lvmsg
        xor     esi,esi
  .col:
        lea     r9,[rbx+o_tmp]
        mov     dword [r9],LVCF_FMT+LVCF_WIDTH+LVCF_TEXT
        xor     eax,eax
        test    esi,esi
        setnz   al                      ; numbers go on the right, like civilized people agreed
        mov     [r9+4],eax
        movzx   eax,byte [colw+rsi]     ; widths are stored in thirds of a pixel at 96 dpi.
        imul    eax,[rbx+o_dpi]         ; times dpi over 32 gets real pixels. one byte each
        shr     eax,5
        mov     [r9+8],eax
        lea     rax,[colnames+rsi*8]
        mov     [r9+16],rax
        mov     edx,LVM_INSERTCOLUMNA
        mov     r8d,esi
        call    lvmsg
        inc     esi
        cmp     esi,7
        jb      .col
        call    SetArrows
        call    Refresh
        call    Retimer
        jmp     .true

  .size:
        ; minimized? remember it. coming back? refresh right now, and the cpu %
        ; comes out as the average over the whole time we were gone. honest
        mov     eax,[rbx+o_iconic]
        xor     ecx,ecx
        cmp     edi,SIZE_MINIMIZED
        sete    cl
        mov     [rbx+o_iconic],ecx
        mov     edi,eax
        mov     rcx,[rbx+o_hlv]
        test    rcx,rcx                 ; the first WM_SIZE shows up before the list exists
        jz      .false
        xor     edx,edx
        xor     r8d,r8d
        xor     r9d,r9d
        movzx   eax,si
        mov     [rsp+32],rax
        shr     esi,16
        mov     [rsp+40],rsi
        mov     qword [rsp+48],SWP_NOZORDER
        call    [SetWindowPos]
        test    edi,edi
        jz      .false
        cmp     [rbx+o_iconic],0
        jne     .false
        call    Refresh
        jmp     .false

  .timer:
        ; a dialog is up, or we're minimized, or paused: nobody wants the work done
        mov     eax,[rbx+o_busy]
        or      eax,[rbx+o_iconic]
        or      eax,[rbx+o_paused]
        jnz     .false
        call    Refresh
        jmp     .false

  .command:
        movzx   eax,di
        cmp     eax,IDOK                ; enter. the dialog eats it before the list sees it,
        jne     @f                      ; so this is where "open file location" lives
        call    OpenLoc
        jmp     .true
    @@:
        cmp     eax,IDCANCEL            ; esc or the X. dialogs call both of those cancel
        jne     .false
        mov     rcx,[rbx+o_hdlg]
        xor     edx,edx
        call    [EndDialog]
        jmp     .true

  .menu:
        mov     rcx,rsi
        call    ContextMenu
        jmp     .true

  .notify:
        mov     eax,[rsi+16]
        cmp     eax,LVN_GETDISPINFOW
        jne     @f
        call    OnDispInfo
        jmp     .false
    @@:
        cmp     eax,NM_CUSTOMDRAW
        jne     @f
        call    OnCustomDraw
        jmp     .result
    @@:
        cmp     eax,LVN_ODFINDITEMW
        jne     @f
        call    OnFind
        jmp     .result
    @@:
        cmp     eax,LVN_COLUMNCLICK
        jne     @f
        mov     ecx,[rsi+28]
        call    OnColumn
        jmp     .false
    @@:
        cmp     eax,LVN_KEYDOWN
        jne     .false
        movzx   ecx,word [rsi+24]
        call    OnKey
        jmp     .false

  .result:
        ; dialogs can't just return a value like a normal window. no, the answer
        ; goes in a special slot and we return TRUE. somebody got paid for this
        movsxd  r8,eax
        mov     rcx,[rbx+o_hdlg]
        xor     edx,edx                 ; DWLP_MSGRESULT
        call    [SetWindowLongPtrW]
  .true:
        mov     eax,1
        jmp     .done
  .false:
        xor     eax,eax
  .done:
        add     rsp,64
        pop     rdi
        pop     rsi
        pop     rbx
        ret

; SendMessage to the list. edx, r8, r9 as usual, rcx filled in here
lvmsg:
        mov     rcx,[rbx+o_hlv]
        jmp     [SendMessageW]

; MessageBox with our name on it. rdx = text, r9d = flags
msgbox:
        mov     rcx,[rbx+o_hdlg]
        lea     r8,[s_tm]
        jmp     [MessageBoxA]

include 'snapshot.inc'
include 'list.inc'
include 'actions.inc'
include 'data.inc'
