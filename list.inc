; list.inc - the listview plumbing. sorting, cell text, colors, type-to-find, keys.
; a lot of code to draw a table. ask any web developer, this is restraint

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

