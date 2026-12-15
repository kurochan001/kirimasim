/*
:name: converting_port_output_1_3_array_instance_11_plain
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
module leaf(output wire logic signed [0:0] p,input logic [0:0] d);
assign (weak1,weak0) p=d;
endmodule
module holder;
logic [0:0] a;
logic [2:0] b;
wire logic signed [4:0] w[-1:0];
leaf u(w[0][3:1],a);
assign (weak1,weak0) w[0][3:1]=b;

initial begin
static int errors=0;
a=1'b0; b=3'b111; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 5'bz000z) ++errors;
if(w[-1] !== 5'bzzzzz) ++errors;
a=1'b1; b=3'b000; #1;
if(u.p !== 1'b1) ++errors;
if(w[0] !== 5'bz111z) ++errors;
if(w[-1] !== 5'bzzzzz) ++errors;
a=1'bx; b=3'bzzz; #1;
if(u.p !== 1'bx) ++errors;
if(w[0] !== 5'bzxxxz) ++errors;
if(w[-1] !== 5'bzzzzz) ++errors;
a=1'bz; b=3'bxxx; #1;
if(u.p !== 1'bz) ++errors;
if(w[0] !== 5'bzxxxz) ++errors;
if(w[-1] !== 5'bzzzzz) ++errors;
a=1'bz; b=3'bzzz; #1;
if(u.p !== 1'bz) ++errors;
if(w[0] !== 5'bzzzzz) ++errors;
if(w[-1] !== 5'bzzzzz) ++errors;
a=1'b1; b=3'bzzz; #1;
if(u.p !== 1'b1) ++errors;
if(w[0] !== 5'bz111z) ++errors;
if(w[-1] !== 5'bzzzzz) ++errors;
a=1'bz; b=3'b000; #1;
if(u.p !== 1'bz) ++errors;
if(w[0] !== 5'bz000z) ++errors;
if(w[-1] !== 5'bzzzzz) ++errors;
a=1'b0; b=3'b110; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 5'bz000z) ++errors;
if(w[-1] !== 5'bzzzzz) ++errors;
$display("errors=%0d",errors);
end
endmodule
module top; holder h(); endmodule
