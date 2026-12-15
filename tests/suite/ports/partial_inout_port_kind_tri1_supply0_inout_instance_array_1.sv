/*
:name: partial_inout_port_kind_tri1_supply0_inout_instance_array_1
:description: Effective net kinds and implicit origins belong to connected physical bits
:tags: ports
:type: simulation
:lrm: 1800-2023 23.3.3.7 28.12 28.15
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_partial_inout_port_kind_matrix.py@2
:top_module: top
:expected_stdout: errors=0
*/
module leaf(inout tri1 [0:0] p,input logic [0:0] d);
assign (weak1,weak0) p=d;
endmodule
module holder;
logic [0:0] a,b;
supply0 [2:0] w[-1:0];
leaf u(w[0][1:1],a);
assign (weak1,weak0) w[0][1:1]=b;

initial begin
static int errors=0;
a='0; b='1; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
if(w[-1] !== 3'b000) ++errors;
a='1; b='0; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
if(w[-1] !== 3'b000) ++errors;
a='x; b='z; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
if(w[-1] !== 3'b000) ++errors;
a='z; b='x; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
if(w[-1] !== 3'b000) ++errors;
a='z; b='z; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
if(w[-1] !== 3'b000) ++errors;
a='1; b='z; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
if(w[-1] !== 3'b000) ++errors;
a='z; b='0; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
if(w[-1] !== 3'b000) ++errors;
a='z; b='z; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
if(w[-1] !== 3'b000) ++errors;
a=1'b0; b=1'b0; #1;
if(u.p !== 1'b0) ++errors;
if(w[0] !== 3'b000) ++errors;
$display("errors=%0d",errors);
end
endmodule
module top; holder h(); endmodule
