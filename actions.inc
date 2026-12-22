; actions.inc - killing things, admin, priority, the rest of the buttons we don't have.
; the part of a task manager people actually open it for

; end the selected process. ecx = 1 to also end everything it spawned
Kill:
        push    rsi
        push    rdi
        push    rbp
        push    r12
        push    r13
        sub     rsp,32
        mov     r12d,ecx
        mov     byte [rbx+o_busy],1     ; a dialog is about to be up. timer, hands off
        call    GetSelRec
        test    rax,rax
        jz      .out
        mov     rsi,rax
        cmp     qword [rsi+R_PID],4
        ja      .ok
        lea     rdx,[s_nice]            ; pid 0 and 4 are the kernel. no.
        mov     r9d,MB_ICONINFORMATION
        call    msgbox
        jmp     .out
  .ok:
        ; the name isn't null terminated in the snapshot, so copy it somewhere that is
        lea     rdi,[rbx+o_name]
        mov     rcx,[rsi+R_LEN]
        push    rsi
        mov     rsi,[rsi+R_NAME]
        rep     movsw
        pop     rsi
        and     word [rdi],0
        lea     rdx,[fmtKill]
        test    r12d,r12d
        jz      @f
        lea     rdx,[fmtTree]
    @@:
        lea     rcx,[rbx+o_buf]
        lea     r8,[rbx+o_name]
        mov     r9,[rsi+R_PID]
        call    [wsprintfA]
        lea     rdx,[rbx+o_buf]
        mov     r9d,MB_YESNO+MB_ICONWARNING+MB_DEFBUTTON2
        call    msgbox
        cmp     eax,IDYES
        jne     .out

        ; mark the victim
        lea     rdi,[rbx+o_kmark]
        mov     ecx,MAXP
        xor     eax,eax
        rep     stosb
        mov     rax,rsi
        sub     rax,[rbx+o_cur]
        cdq                             ; edx = 0. the offset is positive, cdq is one byte
        mov     ecx,RECSZ
        div     ecx
        mov     byte [rbx+o_kmark+rax],1
        test    r12d,r12d
        jz      .kill

        ; tree mode: keep marking children of marked processes until nobody new
        ; shows up. a few passes over a few hundred rows. your cpu won't notice
  .pass:
        xor     r13d,r13d
        xor     esi,esi
  .pi:
        cmp     esi,[rbx+o_count]
        jae     .pend
        cmp     byte [rbx+o_kmark+rsi],0
        jne     .pnext
        mov     eax,esi
        call    recptr
        mov     r8,[rax+R_PPID]
        mov     r9,[rax+R_CREATE]
        xor     edi,edi
  .pj:
        cmp     edi,[rbx+o_count]
        jae     .pnext
        cmp     byte [rbx+o_kmark+rdi],0
        je      .pjn
        mov     eax,edi
        call    recptr
        cmp     [rax+R_PID],r8
        jne     .pjn
        cmp     [rax+R_CREATE],r9       ; a "parent" younger than its kid is a recycled pid.
        ja      .pjn                    ; windows reuses them. we don't fall for it
        mov     byte [rbx+o_kmark+rsi],1
        inc     r13d
        jmp     .pnext
  .pjn:
        inc     edi
        jmp     .pj
  .pnext:
        inc     esi
        jmp     .pi
  .pend:
        test    r13d,r13d
        jnz     .pass

  .kill:
        xor     ebp,ebp                 ; first error we hit, if any
        xor     esi,esi
  .ki:
        cmp     esi,[rbx+o_count]
        jae     .kdone
        cmp     byte [rbx+o_kmark+rsi],0
        je      .kn
        mov     eax,esi
        call    recptr
        mov     r8,[rax+R_PID]
        cmp     r8,[gs:40h]             ; our own pid, straight from the thread block.
        je      .kn                     ; we don't end ourselves. we have some dignity
        mov     ecx,PROCESS_TERMINATE
        xor     edx,edx
        call    [OpenProcess]
        test    rax,rax
        jz      .kerr
        mov     rdi,rax
        mov     rcx,rax
        mov     edx,1
        call    [TerminateProcess]
        test    eax,eax
        jnz     .kclose
        call    .note
  .kclose:
        mov     rcx,rdi
        call    [CloseHandle]
        jmp     .kn
  .kerr:
        call    .note
  .kn:
        inc     esi
        jmp     .ki
  .kdone:
        mov     ecx,ebp
        jecxz   @f
        call    Denied
    @@:
        and     byte [rbx+o_busy],0
        call    Refresh
        jmp     .x
  .out:
        and     byte [rbx+o_busy],0
  .x:
        add     rsp,32
        pop     r13
        pop     r12
        pop     rbp
        pop     rdi
        pop     rsi
        ret
  .note:  ; keep the first error. GetLastError is just this one load, so we skip the call
        test    ebp,ebp
        jnz     @f
        mov     ebp,[gs:68h]
    @@:
        ret

; windows said no. ecx = error code. figure out what kind of no it was
Denied:
        sub     rsp,40
        mov     byte [rbx+o_busy],1
        cmp     ecx,87                  ; invalid parameter: it already died. saved us the trouble
        je      .x
        cmp     ecx,5                   ; access denied
        jne     .other
        cmp     byte [rbx+o_elevated],0
        jne     .prot
        lea     rdx,[s_elev]
        mov     r9d,MB_YESNO+MB_ICONQUESTION
        call    msgbox
        cmp     eax,IDYES
        jne     .x
        call    Relaunch
        jmp     .x
  .prot:
        lea     rdx,[s_prot]
        jmp     .show
  .other:
        mov     r8d,ecx
        lea     rcx,[rbx+o_buf]
        lea     rdx,[fmtErr]
        call    [wsprintfA]
        lea     rdx,[rbx+o_buf]
  .show:
        mov     r9d,MB_ICONERROR
        call    msgbox
  .x:
        and     byte [rbx+o_busy],0
        add     rsp,40
        ret

; start a second copy of ourselves, elevated, then bow out. uac does the asking
Relaunch:
        sub     rsp,56
        or      rcx,-1                  ; -1 is "this process". no handle to open
        xor     edx,edx
        lea     r8,[rbx+o_path]
        lea     r9,[rbx+o_tmp]
        mov     dword [r9],1000
        call    [QueryFullProcessImageNameW]
        mov     rcx,[rbx+o_hdlg]
        lea     rdx,[w_runas]
        lea     r8,[rbx+o_path]
        call    shellexec
        cmp     rax,32
        jbe     @f                      ; they clicked no on uac. their call
        mov     rcx,[rbx+o_hdlg]
        xor     edx,edx
        call    [EndDialog]
    @@:
        add     rsp,56
        ret

; ShellExecuteW with no params, no folder, shown normally. rcx, rdx, r8, r9 as given.
; called with 56 bytes of stack set up, so the two extra args land in our caller's frame
shellexec:
        mov     qword [rsp+40],0
        mov     qword [rsp+48],SW_SHOWNORMAL
        jmp     [ShellExecuteW]

; enter: pop an explorer window with the exe already selected
OpenLoc:
        push    rsi
        sub     rsp,48
        call    GetSelRec
        test    rax,rax
        jz      .x
        mov     ecx,PROCESS_QUERY_LIMITED_INFORMATION
        xor     edx,edx
        mov     r8,[rax+R_PID]
        call    [OpenProcess]
        test    rax,rax
        jz      .err
        mov     rsi,rax
        mov     rax,qword [w_select]    ; '/select,"' goes in front, the path lands
        mov     qword [rbx+o_args],rax  ; right behind it, and we close the quote after
        mov     rax,qword [w_select+8]
        mov     qword [rbx+o_args+8],rax
        mov     ax,word [w_select+16]
        mov     word [rbx+o_args+16],ax
        mov     rcx,rsi
        xor     edx,edx
        lea     r8,[rbx+o_args+18]
        lea     r9,[rbx+o_tmp]
        mov     dword [r9],1000
        call    [QueryFullProcessImageNameW]
        mov     edx,[gs:68h]
        mov     [rbx+o_tmp+4],edx
        mov     [rbx+o_tmp+8],eax
        mov     rcx,rsi
        call    [CloseHandle]
        cmp     dword [rbx+o_tmp+8],0
        je      .qerr
        mov     eax,[rbx+o_tmp]
        mov     dword [rbx+o_args+18+rax*2],'"'
        xor     ecx,ecx
        xor     edx,edx
        lea     r8,[w_explorer]
        lea     r9,[rbx+o_args]
        call    shellexec
        jmp     .x
  .qerr:
        mov     ecx,[rbx+o_tmp+4]
        jmp     .deny
  .err:
        mov     ecx,[gs:68h]
  .deny:
        call    Denied
  .x:
        add     rsp,48
        pop     rsi
        ret

; ctrl+1..5: ecx = 0..4, high down to idle. no realtime. you don't want realtime
SetPri:
        push    rsi
        sub     rsp,32
        mov     esi,[priclass+rcx*4]
        call    GetSelRec
        test    rax,rax
        jz      .x
        mov     ecx,PROCESS_SET_INFORMATION
        xor     edx,edx
        mov     r8,[rax+R_PID]
        call    [OpenProcess]
        test    rax,rax
        jz      .err
        mov     [rbx+o_tmp],rax
        mov     rcx,rax
        mov     edx,esi
        call    [SetPriorityClass]
        mov     esi,eax
        mov     eax,[gs:68h]
        mov     [rbx+o_tmp+8],eax
        mov     rcx,[rbx+o_tmp]
        call    [CloseHandle]
        test    esi,esi
        jnz     .x
        mov     ecx,[rbx+o_tmp+8]
        jmp     .deny
  .err:
        mov     ecx,[gs:68h]
  .deny:
        call    Denied
  .x:
        add     rsp,32
        pop     rsi
        ret

; ctrl+t: always on top, on and off
ToggleTop:
        sub     rsp,56
        xor     byte [rbx+o_ontop],1
        movzx   edx,byte [rbx+o_ontop]
        sub     rdx,2                   ; 1 -> HWND_TOPMOST (-1), 0 -> HWND_NOTOPMOST (-2)
        mov     rcx,[rbx+o_hdlg]
        xor     r8d,r8d
        xor     r9d,r9d
        and     qword [rsp+32],0
        and     qword [rsp+40],0
        mov     qword [rsp+48],SWP_NOMOVE+SWP_NOSIZE
        call    [SetWindowPos]
        add     rsp,56
        ret

; right click. a menu for people who won't read the readme, which is everyone.
; rcx = lparam from WM_CONTEXTMENU: screen x and y, or -1 if they hit the menu key
ContextMenu:
        push    rsi
        push    rdi
        push    rbp
        push    r12
        sub     rsp,56
        mov     r12,rcx
        call    GetSelRec
        test    rax,rax
        jz      .x                      ; nothing selected, nothing to offer
        call    [CreatePopupMenu]
        mov     rbp,rax
        lea     rsi,[mtab]
  .add:
        ; table rows are: id byte, then the text. id 0 is a line, 0FFh is the end
        movzx   edi,byte [rsi]
        inc     rsi
        cmp     edi,0FFh
        je      .show
        mov     edx,MF_SEPARATOR
        xor     r9d,r9d
        test    edi,edi
        jz      .app
        xor     edx,edx
        cmp     edi,20h
        jne     @f
        movzx   edx,byte [rbx+o_ontop]
    @@:
        cmp     edi,21h
        jne     @f
        mov     edx,[rbx+o_paused]
    @@:
        shl     edx,3                   ; 1 -> MF_CHECKED. the tick mark, for the toggles
        mov     r9,rsi
    @@:
        lodsb
        test    al,al
        jnz     @b
  .app:
        mov     rcx,rbp
        mov     r8d,edi
        call    [AppendMenuA]
        jmp     .add
  .show:
        mov     eax,r12d
        cmp     eax,-1
        jne     @f
        lea     rcx,[rbx+o_tmp]         ; menu key: pop it where the mouse is. close enough
        call    [GetCursorPos]
        mov     r8d,[rbx+o_tmp]
        mov     r9d,[rbx+o_tmp+4]
        jmp     .track
    @@:
        movsx   r8d,ax                  ; signed, because the second monitor can live left of zero
        sar     eax,16
        mov     r9d,eax
  .track:
        mov     rcx,rbp
        mov     edx,TPM_RETURNCMD+TPM_RIGHTBUTTON
        and     qword [rsp+32],0
        mov     rax,[rbx+o_hdlg]
        mov     [rsp+40],rax
        and     qword [rsp+48],0
        call    [TrackPopupMenu]
        mov     edi,eax
        mov     rcx,rbp
        call    [DestroyMenu]

        lea     ecx,[rdi-1]             ; 1, 2: end it, end it and its kids
        cmp     ecx,1
        ja      @f
        call    Kill
        jmp     .x
    @@:
        cmp     edi,3
        jne     @f
        call    OpenLoc
        jmp     .x
    @@:
        lea     ecx,[rdi-10h]           ; 10h..14h: priority, high down to idle
        cmp     ecx,4
        ja      @f
        call    SetPri
        jmp     .x
    @@:
        cmp     edi,20h
        jne     @f
        call    ToggleTop
        jmp     .x
    @@:
        cmp     edi,21h
        jne     .x
        xor     [rbx+o_paused],1
        call    UpdateTitle
  .x:
        add     rsp,56
        pop     r12
        pop     rbp
        pop     rdi
        pop     rsi
        ret
