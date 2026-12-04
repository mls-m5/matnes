; Rostbit: metatiles, column streaming, camera and collision lookup.
; Copyright (c) Mattias Lasersköld. All rights reserved.

VISIBLE_COLUMNS = 17

; Metatile ids: 0 air, 1 rock, 2 moss rock, 3 metal, 4 crate, 5 lamp,
; 6 plank, 7 wall texture, 8 magnet plate, 9 gate. Tiles are TL, TR, BL, BR in pattern table 0.
mt_tiles:
    .byte $00, $00, $00, $00
    .byte $40, $41, $42, $43
    .byte $44, $45, $46, $47
    .byte $48, $49, $4A, $4B
    .byte $4C, $4D, $4E, $4F
    .byte $50, $51, $52, $53
    .byte $54, $55, $56, $57
    .byte $58, $59, $5A, $5B
    .byte $5C, $5D, $5E, $5F   ; 8 magnet plate (level 2 ceilings)
    .byte $60, $61, $62, $63   ; 9 the Core's gate (level 2 exit)
mt_palette:
    .byte 0, 0, 1, 2, 0, 3, 0, 0, 2, 3
mt_solid:
    .byte 0, 1, 1, 1, 1, 0, 1, 0, 1, 0
MT_MAGNET = 8

; A = metatile column (0..lvl_cols-1). Fills COLBUF/ATTRBUF and the
; nametable/attribute addresses for upload_column; updates ATTRSHADOW.
build_column:
    STA tmp0
    LDA #0
    STA ptr0+1
    LDA tmp0
    ASL A
    ROL ptr0+1
    ASL A
    ROL ptr0+1
    ASL A
    ROL ptr0+1
    ASL A
    ROL ptr0+1
    CLC
    ADC lvl_data
    STA ptr0
    LDA ptr0+1
    ADC lvl_data+1
    STA ptr0+1
    LDA tmp0          ; Nametable: (column >> 4) & 1; tile column (column & 15) * 2.
    AND #$0F
    ASL A
    STA col_addr_lo
    LDA tmp0
    AND #$10
    LSR A
    LSR A
    ORA #$20
    STA col_addr_hi
    ORA #$03
    STA attr_addr_hi
    LDA tmp0
    AND #$0F
    LSR A
    ORA #$C0
    STA attr_addr_lo
    LDA tmp0          ; Shadow index: nametable * 64 + (column & 15) / 2.
    AND #$10
    ASL A
    ASL A
    STA tmp1
    LDA tmp0
    AND #$0F
    LSR A
    ORA tmp1
    STA tmp1
    LDA #0
    STA tmp3
@tiles:
    LDY tmp3
    LDA (ptr0),Y
    ASL A
    ASL A
    TAX
    TYA
    ASL A
    TAY
    LDA mt_tiles,X
    STA COLBUF,Y
    LDA mt_tiles+2,X
    STA COLBUF+1,Y
    LDA mt_tiles+1,X
    STA COLBUF+30,Y
    LDA mt_tiles+3,X
    STA COLBUF+31,Y
    INC tmp3
    LDA tmp3
    CMP #15
    BNE @tiles
    LDA #0
    STA tmp3
@attributes:
    LDA tmp3          ; Rows 2i (top) and 2i+1 (bottom; row 15 is padding).
    ASL A
    TAY
    INY
    LDA (ptr0),Y
    TAX
    LDA mt_palette,X
    ASL A
    ASL A
    ASL A
    ASL A
    STA tmp2
    DEY
    LDA (ptr0),Y
    TAX
    LDA mt_palette,X
    ORA tmp2
    STA tmp2
    LDA tmp0
    AND #1
    BEQ @even
    ASL tmp2
    ASL tmp2
    LDA #$33
    BNE @merge
@even:
    LDA #$CC
@merge:
    STA ptr1
    LDA tmp3
    ASL A
    ASL A
    ASL A
    ORA tmp1
    TAX
    LDA ATTRSHADOW,X
    AND ptr1
    ORA tmp2
    STA ATTRSHADOW,X
    LDY tmp3
    STA ATTRBUF,Y
    INC tmp3
    LDA tmp3
    CMP #8
    BNE @attributes
    RTS

; Copies the built column to the PPU (vblank or rendering off).
upload_column:
    LDA #CTRL_BASE | CTRL_INC32
    STA PPUCTRL
    LDA col_addr_hi
    STA PPUADDR
    LDA col_addr_lo
    STA PPUADDR
    LDX #0
@left:
    LDA COLBUF,X
    STA PPUDATA
    INX
    CPX #30
    BNE @left
    LDA col_addr_hi
    STA PPUADDR
    LDY col_addr_lo
    INY
    STY PPUADDR
@right:
    LDA COLBUF,X
    STA PPUDATA
    INX
    CPX #60
    BNE @right
    LDA #CTRL_BASE
    STA PPUCTRL
    LDX #0
@attributes:
    LDA attr_addr_hi
    STA PPUADDR
    TXA
    ASL A
    ASL A
    ASL A
    ORA attr_addr_lo
    STA PPUADDR
    LDA ATTRBUF,X
    STA PPUDATA
    INX
    CPX #8
    BNE @attributes
    RTS

; A = (cam >> 4): leftmost column touched by the camera.
camera_column:
    LDA cam_lo
    LSR A
    LSR A
    LSR A
    LSR A
    STA tmp0
    LDA cam_hi
    ASL A
    ASL A
    ASL A
    ASL A
    ORA tmp0
    RTS

; Rendering off: draw the visible columns around the camera, then turn on.
redraw_level:
    JSR render_off
    JSR hide_sprites
    JSR load_palette
    JSR clear_nametables
    JSR camera_column
    STA left_col
    STA right_col
@column:
    LDA right_col
    CMP lvl_cols
    BCS @done
    JSR build_column
    JSR upload_column
    INC right_col
    LDA right_col
    SEC
    SBC left_col
    CMP #VISIBLE_COLUMNS
    BNE @column
@done:
    LDA #0
    STA col_pending
    JSR set_scroll_ctrl
    JMP render_on

set_scroll_ctrl:
    LDA cam_hi
    AND #1
    ORA #CTRL_BASE
    STA scroll_ctrl
    RTS

; Follow the player (player x - 112, clamped to the level) and queue at most
; one new column per frame for the NMI.
update_camera:
    JSR camera_follow
    JMP stream_columns

; cam = player x - 112, clamped to the level.
camera_follow:
    JSR boss_camera   ; Locked onto the boss room during the fight.
    BCS @locked
    JSR collapse_camera ; Level 4 scrolls by itself.
    BCC @follow
@locked:
    JMP @store
@follow:
    SEC
    LDA px_lo
    SBC #112
    STA tmp0
    LDA px_hi
    SBC #0
    STA tmp1
    BPL @not_negative
    LDA #0
    STA tmp0
    STA tmp1
@not_negative:
    LDA tmp1
    CMP lvl_max_cam+1
    BCC @store
    BNE @clamp
    LDA tmp0
    CMP lvl_max_cam
    BCC @store
    BEQ @store
@clamp:
    LDA lvl_max_cam
    STA tmp0
    LDA lvl_max_cam+1
    STA tmp1
@store:
    LDA tmp0
    STA cam_lo
    LDA tmp1
    STA cam_hi
    JMP set_scroll_ctrl

stream_columns:
    LDA cam_lo        ; Column entering on the right: (cam + 256) >> 4.
    LSR A
    LSR A
    LSR A
    LSR A
    STA tmp0
    LDA cam_hi
    CLC
    ADC #1
    ASL A
    ASL A
    ASL A
    ASL A
    ORA tmp0
    CMP right_col
    BCC @left
    LDA right_col
    CMP lvl_cols
    BCS @left
    JSR build_column
    INC right_col
    LDA right_col
    SEC
    SBC left_col
    CMP #33
    BCC @queue
    INC left_col
@queue:
    LDA #1
    STA col_pending
    RTS
@left:
    JSR camera_column
    CMP left_col
    BCS @done
    DEC left_col
    LDA left_col
    JSR build_column
    LDA right_col
    SEC
    SBC left_col
    CMP #33
    BCC @queue
    DEC right_col
    JMP @queue
@done:
    RTS

; A = pixel y (0..255), probe_x = pixel x. Carry set when the metatile there
; is solid. Below the 15 rows counts as air (pits).
solid_at:
    JSR tile_at
    TAX
    LDA mt_solid,X
    LSR A
    RTS

; A = pixel y, probe_x = pixel x: A = metatile id there (0 below the map).
; Clobbers X, Y, tmp1 and ptr1.
tile_at:
    CMP #240
    BCS @air
    LSR A
    LSR A
    LSR A
    LSR A
    TAY
    LDA probe_x_lo
    LSR A
    LSR A
    LSR A
    LSR A
    STA tmp1
    LDA probe_x_hi
    ASL A
    ASL A
    ASL A
    ASL A
    ORA tmp1
    STA tmp1
    LDA #0
    STA ptr1+1
    LDA tmp1
    ASL A
    ROL ptr1+1
    ASL A
    ROL ptr1+1
    ASL A
    ROL ptr1+1
    ASL A
    ROL ptr1+1
    CLC
    ADC lvl_data
    STA ptr1
    LDA ptr1+1
    ADC lvl_data+1
    STA ptr1+1
    LDA (ptr1),Y
    RTS
@air:
    LDA #0
    RTS

; A = level (0-based): copies its level_table entry to lvl_*.
load_level:
    STA level
    TAX
    LDA #0
@times:
    DEX
    BMI @copy
    CLC
    ADC #LEVEL_ENTRY
    JMP @times
@copy:
    TAX
    LDY #0
@byte:
    LDA level_table,X
    STA lvl_data,Y
    INX
    INY
    CPY #LEVEL_ENTRY - 1
    BNE @byte
    LDA level_table,X ; The last byte: the level's mode.
    STA lvl_mode
    RTS
