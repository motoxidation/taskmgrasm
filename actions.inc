; actions.inc - killing things, admin, the right-click menu, priority.
; the part of a task manager people actually open it for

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

