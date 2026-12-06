// The design of the P6 M8 acceptance (docs/notes/p6-acceptance-proposal.md
// section 5): an accumulator with a load, a 16-bit LFSR, a handshake of
// three states, an 8 x 4 multiplier and a four-entry FIFO, on one clock
// with an asynchronous active-low reset. Written for kirimasim's
// acceptance; tools/acceptance_flow.py synthesizes it to a gate-level
// netlist, whose module is acc_net.
module acc(input clk, input rst_n, input [7:0] din, input load, input go,
           input push, input pop,
           output reg [7:0] sum, output reg [15:0] lfsr, output reg [1:0] state,
           output done, output reg [11:0] prod, output [7:0] dout,
           output full, output empty);
  reg [7:0] mem0, mem1, mem2, mem3;
  reg [1:0] wr, rd;
  reg [2:0] count;
  wire write = push && !full;
  wire read = pop && !empty;
  always @(posedge clk or negedge rst_n)
    if (!rst_n) begin
      sum <= 8'd0; lfsr <= 16'hace1; state <= 2'd0; prod <= 12'd0;
      mem0 <= 8'd0; mem1 <= 8'd0; mem2 <= 8'd0; mem3 <= 8'd0;
      wr <= 2'd0; rd <= 2'd0; count <= 3'd0;
    end else begin
      lfsr <= {lfsr[14:0], lfsr[15] ^ lfsr[13] ^ lfsr[12] ^ lfsr[10]};
      if (load) sum <= din; else sum <= sum + (din ^ lfsr[7:0]);
      case (state)
        2'd0: if (go) state <= 2'd1;
        2'd1: state <= sum[0] ? 2'd2 : 2'd1;
        2'd2: state <= 2'd0;
        default: state <= 2'd0;
      endcase
      prod <= din * lfsr[3:0];
      if (write)
        case (wr)
          2'd0: mem0 <= sum;
          2'd1: mem1 <= sum;
          2'd2: mem2 <= sum;
          default: mem3 <= sum;
        endcase
      if (write) wr <= wr + 2'd1;
      if (read) rd <= rd + 2'd1;
      count <= count + {2'd0, write} - {2'd0, read};
    end
  assign done = state == 2'd2;
  assign full = count == 3'd4;
  assign empty = count == 3'd0;
  assign dout = rd == 2'd0 ? mem0 : rd == 2'd1 ? mem1 : rd == 2'd2 ? mem2 : mem3;
endmodule
