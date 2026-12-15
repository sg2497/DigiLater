-- full adder: the circuit we will compile end to end
entity full_adder is
  port ( a, b, cin : in  std_logic;
         sum, cout : out std_logic );
end full_adder;

architecture rtl of full_adder is
  signal x : std_logic;          -- a xor b
begin
  x    <= a xor b;
  sum  <= x xor cin;
  cout <= (a and b) or (cin and x);
end rtl;
