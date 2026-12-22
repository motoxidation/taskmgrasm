; snapshot.inc - asks windows what is running, does the cpu math, writes the title.
; the part that actually knows things. everything else is furniture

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
        mov     dword [memst],64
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

