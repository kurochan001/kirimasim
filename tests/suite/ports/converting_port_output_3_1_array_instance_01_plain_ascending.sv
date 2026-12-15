/*
:name: converting_port_output_3_1_array_instance_01_plain_ascending
:description: Converting net ports resolve directional strong carriers without identity collapse
:tags: ports
:type: simulation
:lrm: 1800-2023 4.9.6 23.3.3.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_converting_port_matrix.py@2
:top_module: top
:expected_stdout: errors=0
*/
module leaf(output wire logic [2:0] p,input logic [2:0] d);
assign (weak1,weak0) p=d;
endmodule
module holder;
logic [2:0] a;
logic [0:0] b;
wire logic signed [0:2] w[-1:0];
leaf u(w[0][1:1],a);
assign (weak1,weak0) w[0][1:1]=b;

initial begin
static int errors=0;
a=3'b000; b=1'b1; #1;
if(u.p !== 3'b000) ++errors;
if(w[0] !== 3'bz0z) ++errors;
if(w[-1] !== 3'bzzz) ++errors;
a=3'b111; b=1'b0; #1;
if(u.p !== 3'b111) ++errors;
if(w[0] !== 3'bz1z) ++errors;
if(w[-1] !== 3'bzzz) ++errors;
a=3'bxxx; b=1'bz; #1;
if(u.p !== 3'bxxx) ++errors;
if(w[0] !== 3'bzxz) ++errors;
if(w[-1] !== 3'bzzz) ++errors;
a=3'bzzz; b=1'bx; #1;
if(u.p !== 3'bzzz) ++errors;
if(w[0] !== 3'bzxz) ++errors;
if(w[-1] !== 3'bzzz) ++errors;
a=3'bzzz; b=1'bz; #1;
if(u.p !== 3'bzzz) ++errors;
if(w[0] !== 3'bzzz) ++errors;
if(w[-1] !== 3'bzzz) ++errors;
a=3'b111; b=1'bz; #1;
if(u.p !== 3'b111) ++errors;
if(w[0] !== 3'bz1z) ++errors;
if(w[-1] !== 3'bzzz) ++errors;
a=3'bzzz; b=1'b0; #1;
if(u.p !== 3'bzzz) ++errors;
if(w[0] !== 3'bz0z) ++errors;
if(w[-1] !== 3'bzzz) ++errors;
a=3'b110; b=1'b0; #1;
if(u.p !== 3'b110) ++errors;
if(w[0] !== 3'bz0z) ++errors;
if(w[-1] !== 3'bzzz) ++errors;
$display("errors=%0d",errors);
end
endmodule
module top; holder h(); endmodule
