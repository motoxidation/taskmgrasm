; snapshot.inc - asks windows what is running, does the cpu math, writes the title.
; the part that actually knows things. everything else is furniture

; take a fresh snapshot of every process on the box. one syscall. ONE.
; the toolhelp-and-openprocess-each-one crowd can stop reading here
Refresh:
        push    rsi
        push    rdi
        push    rbp
        push    r12
        sub     rsp,40
        mov     ecx,5                   ; SystemProcessInformation
        lea     rdx,[rbx+o_snap]
        mov     r8d,SNAPSZ
        xor     r9d,r9d
        call    [NtQuerySystemInformation]
        test    eax,eax
        jnz     .out

        ; whole-system cpu. kernel time includes idle time, because of course it does
        lea     rcx,[rbx+o_tmp]
        lea     rdx,[rcx+8]
        lea     r8,[rcx+16]
        call    [GetSystemTimes]
        mov     rax,[rbx+o_tmp+8]
        add     rax,[rbx+o_tmp+16]
        mov     rcx,rax
        sub     rcx,[rbx+o_lastTot]
        mov     [rbx+o_lastTot],rax
        mov     rax,[rbx+o_tmp]
        mov     rdx,rax
        sub     rdx,[rbx+o_lastIdl]
        mov     [rbx+o_lastIdl],rax
        test    rcx,rcx
        jnz     @f
        inc     ecx                     ; no dividing by zero on my watch
    @@:
        mov     [rbx+o_dTot],rcx
        mov     rax,rcx
        sub     rax,rdx
        imul    rax,rax,1000
        xor     edx,edx
        div     rcx
        mov     [rbx+o_sysCpu],eax

        call    SaveSel

        ; last round's records become "prev" so we can diff against them
        mov     rax,[rbx+o_cur]
        xchg    rax,[rbx+o_prev]
        mov     [rbx+o_cur],rax
        mov     eax,[rbx+o_count]
        mov     [rbx+o_pcount],eax

        lea     rsi,[rbx+o_snap]
        mov     rdi,[rbx+o_cur]
        xor     ebp,ebp                 ; processes
        xor     r12d,r12d               ; threads
  .walk:
        ; offsets are SYSTEM_PROCESS_INFORMATION on x64. "undocumented", and
        ; also unchanged since vista. i'll take my chances
        movzx   eax,word [rsi+38h]
        shr     eax,1
        mov     [rdi+R_LEN],rax
        mov     rax,[rsi+40h]
        test    rax,rax
        jnz     @f
        lea     rax,[w_idle]            ; pid 0 has no name. the kernel is too cool for one
        mov     byte [rdi+R_LEN],19
    @@:
        mov     [rdi+R_NAME],rax
        lea     rdx,[fieldmap]          ; five qwords copied by table, not by hand
        mov     ecx,5
    @@:
        movzx   eax,byte [rdx]
        mov     rax,[rsi+rax]
        movzx   r8d,byte [rdx+1]
        mov     [rdi+r8],rax
        add     rdx,2
        loop    @b
        mov     eax,[rsi+4]
        mov     [rdi+R_THR],rax
        add     r12,rax
        mov     eax,[rsi+60h]
        mov     [rdi+R_HND],rax
        mov     rax,[rsi+28h]
        add     rax,[rsi+30h]
        mov     [rdi+R_TIME],rax
  .match:
        ; find it in the last snapshot. linear scan, a few hundred squared is
        ; still nothing. put the hash table textbook down
        mov     rdx,[rdi+R_PID]
        mov     r8,[rdi+R_CREATE]
        mov     r9,[rbx+o_prev]
        mov     ecx,[rbx+o_pcount]
        xor     r10d,r10d               ; cpu ticks since last time
        xor     r11d,r11d               ; age
        jrcxz   .new
  .find:
        cmp     [r9+R_PID],rdx
        jne     .next
        cmp     [r9+R_CREATE],r8
        jne     .next
        mov     r10,rax
        sub     r10,[r9+R_TIME]
        mov     r11,[r9+R_AGE]
        inc     r11
        jmp     .found
  .next:
        add     r9,RECSZ
        loop    .find
  .new:
        cmp     [rbx+o_firstRun],0
        je      .found
        mov     r11b,99                 ; first snapshot: everybody is old news
  .found:
        mov     [rdi+R_AGE],r11
        mov     rax,r10
        imul    rax,rax,1000
        xor     edx,edx
        div     qword [rbx+o_dTot]
        mov     [rdi+R_CPU],rax

        inc     ebp
        add     rdi,RECSZ
        cmp     ebp,MAXP
        jae     .walked
        test    rsi,rsi                 ; rsi = 0 means the interrupts row just went in
        jz      .walked
        mov     eax,[rsi]               ; NextEntryOffset. zero means that was the last one
        add     rsi,rax
        test    eax,eax
        jnz     .walk

        ; one more row that isn't a process. time spent answering hardware and
        ; running driver callbacks gets billed to nobody, so a bad driver eats
        ; your cpu and every task manager shrugs. ask the cpus directly instead
        mov     ecx,8                   ; SystemProcessorPerformanceInformation
        lea     rdx,[rbx+o_cpus]
        mov     r8d,48*256
        lea     r9,[rbx+o_tmp]
        call    [NtQuerySystemInformation]
        mov     eax,[rbx+o_tmp]
        xor     edx,edx
        mov     ecx,48
        div     ecx                     ; 48 bytes per cpu
        mov     ecx,eax
        lea     rdx,[rbx+o_cpus]
        xor     eax,eax
        jrcxz   .sum
    @@:
        add     rax,[rdx+24]            ; dpc time
        add     rax,[rdx+32]            ; interrupt time
        add     rdx,48
        loop    @b
  .sum:
        push    rax
        push    rdi
        xor     eax,eax
        mov     ecx,RECSZ/8
        rep     stosq                   ; zero it. memory, threads, handles: none
        pop     rdi
        pop     rax
        mov     [rdi+R_TIME],rax
        lea     rcx,[w_intr]
        mov     [rdi+R_NAME],rcx
        mov     byte [rdi+R_LEN],10
        mov     byte [rdi+R_PID],1      ; real pids are multiples of 4. 1 is ours
        xor     esi,esi
        jmp     .match
  .walked:
        mov     [rbx+o_count],ebp
        mov     [rbx+o_thr],r12
        and     [rbx+o_firstRun],0

        call    SortIdx
        mov     edx,LVM_SETITEMCOUNT
        mov     r8d,ebp
        mov     r9d,LVSICF_NOINVALIDATEALL+LVSICF_NOSCROLL
        call    lvmsg
        call    Redraw
        call    RestoreSel
        call    UpdateTitle
  .out:
        add     rsp,40
        pop     r12
        pop     rbp
        pop     rdi
        pop     rsi
        ret

; the title bar is our status bar. a whole extra control? in this economy?
UpdateTitle:
        sub     rsp,104                 ; thirteen arguments to wsprintf. yes, thirteen
        lea     rcx,[rbx+o_tmp]
        mov     dword [rcx],64
        call    [GlobalMemoryStatusEx]
        mov     eax,[rbx+o_sysCpu]
        call    tenths
        mov     r8d,eax
        mov     r9d,edx
        mov     rax,[rbx+o_tmp+8]
        sub     rax,[rbx+o_tmp+16]
        call    gb
        mov     [rsp+32],rax
        mov     [rsp+40],rdx
        mov     rax,[rbx+o_tmp+8]
        call    gb
        mov     [rsp+48],rax
        mov     [rsp+56],rdx
        mov     eax,[rbx+o_count]
        dec     eax                     ; the interrupts row isn't a process
        mov     [rsp+64],rax
        mov     rax,[rbx+o_thr]
        mov     [rsp+72],rax
        mov     eax,[rbx+o_ivIdx]
        movzx   eax,word [intervals+rax*2]
        mov     [rsp+80],rax
        lea     rax,[s_empty]
        lea     rcx,[s_paused]
        cmp     [rbx+o_paused],0
        cmovne  rax,rcx
        mov     [rsp+88],rax
        lea     rax,[s_empty]
        lea     rcx,[s_admin]
        cmp     [rbx+o_elevated],0
        cmovne  rax,rcx
        mov     [rsp+96],rax
        lea     rcx,[rbx+o_buf]
        lea     rdx,[fmtTitle]
        call    [wsprintfA]
        mov     rcx,[rbx+o_hdlg]
        lea     rdx,[rbx+o_buf]
        call    [SetWindowTextA]
        add     rsp,104
        ret

; rax = bytes. eax = whole gigabytes, edx = tenths. megabyte math first so it fits
gb:
        shr     rax,20
        imul    eax,eax,10
        shr     eax,10
; eax = value in tenths. eax = whole part, edx = the tenth
tenths:
        xor     edx,edx
        mov     ecx,10
        div     ecx
        ret

; (re)arm the refresh timer. same id every time, so windows just replaces it
Retimer:
        mov     eax,[rbx+o_ivIdx]
        movzx   r8d,word [intervals+rax*2]
        mov     rcx,[rbx+o_hdlg]
        mov     edx,1
        xor     r9d,r9d
        jmp     [SetTimer]

Redraw:
        mov     rcx,[rbx+o_hlv]
        xor     edx,edx
        xor     r8d,r8d
        jmp     [InvalidateRect]
