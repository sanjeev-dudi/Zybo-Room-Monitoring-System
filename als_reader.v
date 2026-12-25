`timescale 1ns / 1ps
// Pmod ALS (ADC081S021), 100 MHz fabric, 2 MHz SPI, idle-high clock.
// Request on rising edge. Done stays high until next accepted request.
module als_reader (
    input clk, resetn, request, sdo,
    output reg cs_n, sclk,
    output reg [7:0] data,
    output reg busy, done
);
    reg request_d;
    reg [4:0] divider;
    reg [3:0] bit_index;
    reg [7:0] shift_data;
    reg finishing;
    always @(posedge clk) begin
        if (!resetn) begin
            request_d <= 0; divider <= 0; bit_index <= 0;
            shift_data <= 0; finishing <= 0;
            cs_n <= 1; sclk <= 1; data <= 0; busy <= 0; done <= 0;
        end else begin
            request_d <= request;
            if (!busy) begin
                if (request && !request_d) begin
                    cs_n <= 0; sclk <= 1; busy <= 1; done <= 0;
                    divider <= 0; bit_index <= 0; shift_data <= 0; finishing <= 0;
                end
            end else if (divider == 24) begin
                divider <= 0;
                if (finishing) begin
                    cs_n <= 1; sclk <= 1; busy <= 0; done <= 1;
                    data <= shift_data; finishing <= 0;
                end else if (sclk) begin
                    sclk <= 0;
                end else begin
                    // Capture on rising edges after the ADC changes SDO on falling edges.
                    sclk <= 1;
                    // First three samples are leading zeros; next eight are MSB first.
                    if (bit_index >= 3 && bit_index <= 10)
                        shift_data <= {shift_data[6:0], sdo};
                    if (bit_index == 15) finishing <= 1;
                    else bit_index <= bit_index + 1'b1;
                end
            end else divider <= divider + 1'b1;
        end
    end
endmodule
