// The variables that hold the values of productions (18.17.7) stand in the
// order of the text, whatever item of the rule generates them.
module top;
  bit c;
  int n = 2;
  initial begin
    randsequence (main)
      main : s r if (c) b else i repeat (n) l case (n) 1 : h; default : t; 2 : g; endcase s v
        { $display("%s %s %0.2f %0d %0d %0d", s[1], s[2], r, b, i, l); };
      string s : { return "s"; };
      real r : { return 0.25; };
      byte b : { return 3; };
      int i : { return 4; };
      longint l : { return 5; };
      shortint h : { return 6; };
      time t : { return 7; };
      integer g : { return 8; };
      v : { n++; };
    endsequence
    randsequence (main)
      main : rand join z y x w := 1 { $display("%0d %0d %0d %0d", z, y, x, w); };
      int w : { return 1; };
      int x : { return 2; };
      int y : { return 3; };
      int z : { return 4; };
    endsequence
  end
endmodule
