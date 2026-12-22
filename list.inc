; list.inc - the listview plumbing. sorting, cell text, colors, type-to-find, keys.
; a lot of code to draw a table. ask any web developer, this is restraint

; rax = record of the selected row, or 0 if nothing is selected
GetSelRec:
        sub     rsp,40
        mov     edx,LVM_GETNEXTITEM
        or      r8,-1
        mov     r9d,LVNI_SELECTED
        call    lvmsg
        add     rsp,40
        cmp     eax,[rbx+o_count]       ; also catches -1. unsigned math is a gift
        jb      rowrec
        xor     eax,eax
        ret
; eax = row number -> rax = its record
rowrec:
        mov     eax,eax
        mov     eax,[rbx+o_idx+rax*4]
; eax = record number -> rax = its record
recptr:
        imul    eax,eax,RECSZ
        add     rax,[rbx+o_cur]
        ret

; the list only knows row numbers, and rows move when things re-sort. so we
; remember who was selected by pid. otherwise the highlight wanders off like a
; toddler at a mall
SaveSel:
        push    rax
        call    GetSelRec
        test    rax,rax
        jz      @f
        mov     rax,[rax+R_PID]
        jmp     .s
    @@:
        dec     rax
  .s:
        mov     [rbx+o_selPid],rax
        pop     rax
        ret

RestoreSel:
        push    rsi
        sub     rsp,32
        xor     esi,esi
  .scan:
        cmp     esi,[rbx+o_count]
        jae     .out                    ; it died. we don't select ghosts
        mov     eax,esi
        call    rowrec
        mov     rdx,[rbx+o_selPid]
        cmp     [rax+R_PID],rdx
        je      .hit
        inc     esi
        jmp     .scan
  .hit:
        mov     edx,LVM_GETNEXTITEM
        or      r8,-1
        mov     r9d,LVNI_SELECTED
        call    lvmsg
        cmp     eax,esi
        je      .out                    ; already there. leave it alone
        lea     r9,[rbx+o_tmp]
        mov     dword [r9+16],LVIS_SELECTED+LVIS_FOCUSED
        and     dword [r9+12],0
        mov     edx,LVM_SETITEMSTATE
        or      r8,-1
        call    lvmsg
        lea     r9,[rbx+o_tmp]
        mov     dword [r9+12],LVIS_SELECTED+LVIS_FOCUSED
        mov     edx,LVM_SETITEMSTATE
        mov     r8d,esi
        call    lvmsg
  .out:
        add     rsp,32
        pop     rsi
        ret

; insertion sort on an index array. yes, insertion sort. it's stable, it's
; tiny, and n is a few hundred. we timed it: 2 microseconds. quicksort is not
; a personality
SortIdx:
        push    rsi
        push    rdi
        push    rbp
        push    r12
        sub     rsp,40
        xor     eax,eax
  .fill:
        cmp     eax,[rbx+o_count]
        jae     .filled
        mov     [rbx+o_idx+rax*4],eax
        inc     eax
        jmp     .fill
  .filled:
        mov     esi,1
  .outer:
        cmp     esi,[rbx+o_count]
        jae     .done
        mov     ebp,[rbx+o_idx+rsi*4]
        mov     edi,esi
  .inner:
        test    edi,edi
        jz      .place
        mov     r12d,[rbx+o_idx+rdi*4-4]
        mov     ecx,r12d
        mov     edx,ebp
        call    Compare
        test    eax,eax
        jle     .place
        mov     [rbx+o_idx+rdi*4],r12d
        dec     edi
        jmp     .inner
  .place:
        mov     [rbx+o_idx+rdi*4],ebp
        inc     esi
        jmp     .outer
  .done:
        add     rsp,40
        pop     r12
        pop     rbp
        pop     rdi
        pop     rsi
        ret

; ecx, edx = record numbers. eax < 0 if ecx sorts first, > 0 if edx does
Compare:
        sub     rsp,40
        imul    ecx,ecx,RECSZ
        add     rcx,[rbx+o_cur]
        imul    edx,edx,RECSZ
        add     rdx,[rbx+o_cur]
        mov     eax,[rbx+o_sortCol]
        test    eax,eax
        jnz     .num
        mov     r8,rdx
        mov     rdx,[rcx+R_LEN]
        mov     rcx,[rcx+R_NAME]
        mov     r9,[r8+R_LEN]
        mov     r8,[r8+R_NAME]
        mov     dword [rsp+32],1        ; ignore case
        call    [CompareStringOrdinal]
        sub     eax,2                   ; 1/2/3 becomes -1/0/1. thanks for the api design, guys
        jmp     .dir
  .num:
        mov     r8,[rcx+rax*8+8]
        cmp     r8,[rdx+rax*8+8]
        seta    al
        setb    cl
        sub     al,cl
        movsx   eax,al
  .dir:
        imul    eax,[rbx+o_sortDir]
        add     rsp,40
        ret

; click a header: sort by it. click it again: flip it. groundbreaking ux
OnColumn:
        push    rax
        cmp     ecx,[rbx+o_sortCol]
        jne     .new
        neg     [rbx+o_sortDir]
        jmp     .go
  .new:
        mov     [rbx+o_sortCol],ecx
        or      [rbx+o_sortDir],-1      ; numbers: biggest first, that's what you're hunting
        jecxz   @f
        jmp     .go
    @@:
        neg     [rbx+o_sortDir]         ; names: a to z, as god and the alphabet intended
  .go:
        call    SaveSel
        call    SortIdx
        call    SetArrows
        call    Redraw
        call    RestoreSel
        pop     rax
        ret

; little arrows on the sorted column header
SetArrows:
        push    rsi
        push    rdi
        sub     rsp,40
        mov     edx,LVM_GETHEADER
        xor     r8d,r8d
        xor     r9d,r9d
        call    lvmsg
        mov     rdi,rax
        xor     esi,esi
  .each:
        lea     r9,[rbx+o_tmp]
        mov     dword [r9],HDI_FORMAT
        xor     eax,eax
        test    esi,esi
        setnz   al                      ; HDF_RIGHT is 1, HDF_LEFT is 0. handy
        or      eax,HDF_STRING
        cmp     esi,[rbx+o_sortCol]
        jne     .set
        or      eax,200h                ; sort down
        cmp     [rbx+o_sortDir],0
        jl      .set
        xor     eax,600h                ; sort up instead
  .set:
        mov     [r9+28],eax
        mov     rcx,rdi
        mov     edx,HDM_SETITEMW
        mov     r8d,esi
        call    [SendMessageW]
        inc     esi
        cmp     esi,7
        jb      .each
        add     rsp,40
        pop     rdi
        pop     rsi
        ret

; the listview wants text for one cell. rsi = NMLVDISPINFOW. write it, go away
OnDispInfo:
        test    byte [rsi+24],LVIF_TEXT
        jz      .ret
        mov     eax,[rsi+28]
        cmp     eax,[rbx+o_count]
        jae     .ret
        call    rowrec
        mov     rdx,rax
        mov     rdi,[rsi+48]
        mov     ecx,[rsi+32]
        jrcxz   .name
        cmp     qword [rdx+R_PID],1     ; the interrupts row only has a name and a cpu
        jne     @f
        cmp     ecx,2
        jne     .term
    @@:
        mov     rax,[rdx+rcx*8+8]
        xor     r9d,r9d
        cmp     ecx,2
        je      .tenth
        cmp     ecx,3
        jb      .plain
        cmp     ecx,4
        ja      .plain
        imul    rax,rax,10              ; bytes to tenths of a megabyte. 1048576, fight me
        shr     rax,20
        inc     r9d
  .tenth:
        call    tenths
        push    rdx
        call    utoa
        mov     al,'.'
        stosw
        pop     rax
        call    utoa
        test    r9d,r9d
        jz      .term
        mov     eax,'M' shl 16 + ' '
        stosd
        mov     al,'B'
        stosw
        jmp     .term
  .plain:
        call    utoa
  .term:
        xor     eax,eax
        stosw
  .ret:
        ret
  .name:
        mov     ecx,[rsi+56]            ; room in their buffer, minus the terminator
        dec     ecx
        cmp     rcx,[rdx+R_LEN]
        jbe     @f
        mov     rcx,[rdx+R_LEN]
    @@:
        mov     rsi,[rdx+R_NAME]
        rep     movsw
        jmp     .term

; eax -> decimal digits at rdi as utf-16. wsprintf is for people who can't divide
utoa:
        xor     r8d,r8d
        mov     ecx,10
    @@:
        xor     edx,edx
        div     ecx
        add     edx,'0'
        push    rdx
        inc     r8d
        test    eax,eax
        jnz     @b
    @@:
        pop     rax
        stosw
        dec     r8d
        jnz     @b
        ret

; row colors. rsi = NMLVCUSTOMDRAW. new processes get mint green for a few
; seconds so you can catch whatever just snuck in. busy ones go orange, hotter
; the busier. you'd think a 60 meg task manager could manage this. it can't
OnCustomDraw:
        mov     eax,[rsi+24]
        cmp     eax,CDDS_PREPAINT
        jne     @f
        mov     al,CDRF_NOTIFYITEMDRAW
        ret
    @@:
        cmp     eax,CDDS_ITEMPREPAINT
        jne     .default
        mov     eax,[rsi+56]
        cmp     eax,[rbx+o_count]
        jae     .default
        call    rowrec
        cmp     qword [rax+R_AGE],3
        jae     .heat
        mov     dword [rsi+84],0C8F0C8h ; mint. colorref is BGR because of course it is
        jmp     .colored
  .heat:
        cmp     qword [rax+R_PID],0     ; the idle process is "busy" being idle. not hot
        je      .default
        mov     rcx,[rax+R_CPU]
        cmp     ecx,10                  ; under 1% isn't worth a crayon
        jb      .default
        cmp     ecx,300
        jbe     @f
        mov     ecx,300                 ; 30% and up is full orange. it's on fire, we get it
    @@:
        imul    edx,ecx,77              ; green drops by ~0.3 per tenth of a percent
        shr     edx,8
        neg     edx
        add     edx,255
        imul    eax,ecx,171             ; blue drops by ~0.67. white slides to orange
        shr     eax,8
        neg     eax
        add     eax,255
        shl     eax,16
        mov     ah,dl
        mov     al,0FFh
        mov     [rsi+84],eax
  .colored:
        mov     eax,CDRF_NEWFONT
        ret
  .default:
        xor     eax,eax
        ret

; type a name and the list jumps to it. the listview does the typing part, we
; answer "where's the row starting with this". rsi = NMLVFINDITEMW
OnFind:
        push    rbp
        push    r12
        push    r13
        push    r14
        sub     rsp,40
        or      eax,-1
        test    byte [rsi+32],LVFI_STRING
        jz      .x
        mov     r12,[rsi+40]
        xor     ebp,ebp
    @@:
        cmp     word [r12+rbp*2],0
        je      @f
        inc     ebp
        jmp     @b
    @@:
        test    ebp,ebp
        jz      .x
        mov     r13d,[rsi+24]           ; where to start looking
        xor     r14d,r14d
  .next:
        cmp     r14d,[rbx+o_count]
        jae     .none
        lea     eax,[r13+r14]
        xor     edx,edx
        div     [rbx+o_count]           ; wrap around the end. the listview expects it
        mov     esi,edx
        mov     eax,edx
        call    rowrec
        cmp     [rax+R_LEN],rbp
        jb      .skip
        mov     rcx,[rax+R_NAME]
        mov     edx,ebp
        mov     r8,r12
        mov     r9d,ebp
        mov     dword [rsp+32],1
        call    [CompareStringOrdinal]
        cmp     eax,2
        jne     .skip
        mov     eax,esi
        jmp     .x
  .skip:
        inc     r14d
        jmp     .next
  .none:
        or      eax,-1
  .x:
        add     rsp,40
        pop     r14
        pop     r13
        pop     r12
        pop     rbp
        ret

; keyboard. ecx = virtual key. every menu item has a key, and the menu tells
; you which, so you can stop using the menu
OnKey:
        push    rsi
        sub     rsp,32
        mov     esi,ecx
        mov     ecx,VK_CONTROL
        call    [GetKeyState]
        test    ax,ax
        js      .ctrl
        cmp     esi,VK_DELETE
        je      .del
        cmp     esi,VK_SPACE
        je      .pause
        cmp     esi,VK_F5
        je      .refresh
        cmp     esi,VK_ADD
        je      .faster
        cmp     esi,0BBh                ; VK_OEM_PLUS, the = key wearing a hat
        je      .faster
        cmp     esi,VK_SUBTRACT
        je      .slower
        cmp     esi,0BDh                ; VK_OEM_MINUS
        je      .slower
        jmp     .x
  .ctrl:
        cmp     esi,'T'
        jne     @f
        call    ToggleTop
        jmp     .x
    @@:
        lea     ecx,[rsi-'1']           ; ctrl+1 through ctrl+5: high down to idle
        cmp     ecx,4
        ja      .x
        call    SetPri
        jmp     .x
  .del:
        mov     ecx,VK_SHIFT
        call    [GetKeyState]
        xor     ecx,ecx
        test    ax,ax                   ; shift means "the whole family"
        jns     @f
        inc     ecx
    @@:
        call    Kill
        jmp     .x
  .pause:
        xor     [rbx+o_paused],1
        jmp     .title
  .refresh:
        call    Refresh
        jmp     .x
  .faster:
        cmp     [rbx+o_ivIdx],0
        je      .x
        dec     [rbx+o_ivIdx]
        jmp     .retime
  .slower:
        cmp     [rbx+o_ivIdx],4
        je      .x
        inc     [rbx+o_ivIdx]
  .retime:
        call    Retimer
  .title:
        call    UpdateTitle
  .x:
        add     rsp,32
        pop     rsi
        ret
