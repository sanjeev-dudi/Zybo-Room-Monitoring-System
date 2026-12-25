`timescale 1ns / 1ps
// Zybo Z7 room monitor. GPIO mapping is defined here; C and XDC must match.
// Change room_bd_wrapper below if your generated wrapper has another name.
module room_top (
    inout [14:0] DDR_addr,
    inout [2:0] DDR_ba,
    inout DDR_cas_n, DDR_ck_n, DDR_ck_p, DDR_cke, DDR_cs_n,
    inout [3:0] DDR_dm,
    inout [31:0] DDR_dq,
    inout [3:0] DDR_dqs_n, DDR_dqs_p,
    inout DDR_odt, DDR_ras_n, DDR_reset_n, DDR_we_n,
    inout FIXED_IO_ddr_vrn, FIXED_IO_ddr_vrp,
    inout [53:0] FIXED_IO_mio,
    inout FIXED_IO_ps_clk, FIXED_IO_ps_porb, FIXED_IO_ps_srstb,
    input [3:0] btn,
    output [1:0] led,
    output als_cs_n, als_sclk,
    input als_sdo,
    inout tmp_scl, tmp_sda,
    output oled_cs_n, oled_sdin, oled_sclk, oled_dc,
    output oled_res_n, oled_vbatc, oled_vddc
);
    wire [11:0] gpio_out;
    wire [15:0] gpio_in;
    wire fabric_clk, fabric_resetn;
    wire [7:0] als_data;
    wire als_busy, als_done;

    room_bd_wrapper bd (
        .DDR_addr(DDR_addr), .DDR_ba(DDR_ba), .DDR_cas_n(DDR_cas_n),
        .DDR_ck_n(DDR_ck_n), .DDR_ck_p(DDR_ck_p), .DDR_cke(DDR_cke),
        .DDR_cs_n(DDR_cs_n), .DDR_dm(DDR_dm), .DDR_dq(DDR_dq),
        .DDR_dqs_n(DDR_dqs_n), .DDR_dqs_p(DDR_dqs_p), .DDR_odt(DDR_odt),
        .DDR_ras_n(DDR_ras_n), .DDR_reset_n(DDR_reset_n), .DDR_we_n(DDR_we_n),
        .FIXED_IO_ddr_vrn(FIXED_IO_ddr_vrn), .FIXED_IO_ddr_vrp(FIXED_IO_ddr_vrp),
        .FIXED_IO_mio(FIXED_IO_mio), .FIXED_IO_ps_clk(FIXED_IO_ps_clk),
        .FIXED_IO_ps_porb(FIXED_IO_ps_porb), .FIXED_IO_ps_srstb(FIXED_IO_ps_srstb),
        .fabric_clk(fabric_clk), .fabric_resetn(fabric_resetn),
        .gpio_out(gpio_out), .gpio_in(gpio_in)
    );

    assign led = fabric_resetn ? gpio_out[1:0] : 2'b00;
    // Open drain: a 1 requests low, a 0 releases the line. External pull-ups required.
    wire scl_read, sda_read;
    IOBUF scl_buf (.I(1'b0), .T(~(fabric_resetn & gpio_out[2])), .O(scl_read), .IO(tmp_scl));
    IOBUF sda_buf (.I(1'b0), .T(~(fabric_resetn & gpio_out[3])), .O(sda_read), .IO(tmp_sda));

    // Inverted active-low controls provide safe defaults with GPIO reset value zero.
    assign oled_cs_n  = ~(fabric_resetn & gpio_out[4]);
    assign oled_sdin  = fabric_resetn & gpio_out[5];
    assign oled_sclk  = fabric_resetn & gpio_out[6];
    assign oled_dc    = fabric_resetn & gpio_out[7];
    assign oled_res_n = fabric_resetn & gpio_out[8];
    assign oled_vbatc = ~(fabric_resetn & gpio_out[9]);
    assign oled_vddc  = ~(fabric_resetn & gpio_out[10]);

    als_reader light_reader (
        .clk(fabric_clk), .resetn(fabric_resetn), .request(gpio_out[11]),
        .sdo(als_sdo), .cs_n(als_cs_n), .sclk(als_sclk),
        .data(als_data), .busy(als_busy), .done(als_done)
    );

    // Synchronize asynchronous button and I2C input signals into the fabric clock.
    (* ASYNC_REG = "TRUE" *) reg [5:0] input_meta, input_sync;
    always @(posedge fabric_clk) begin
        if (!fabric_resetn) begin
            input_meta <= 6'b110000;
            input_sync <= 6'b110000;
        end else begin
            input_meta <= {sda_read, scl_read, btn};
            input_sync <= input_meta;
        end
    end
    // [15] done, [14] busy, [13:6] ALS data, [5] SDA, [4] SCL, [3:0] buttons
    assign gpio_in = {als_done, als_busy, als_data, input_sync};
endmodule
