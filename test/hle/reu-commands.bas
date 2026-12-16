5 d=peek(186)
10 open15,d,15,"r-l:t.g64":gosub100
20 open15,d,15,"r-i":gosub100
30 open15,d,15,"r-s:out.g64":gosub100
35 open15,d,15,"r-s:out.g64":gosub100
40 open15,d,15,"r-i":gosub100
45 open15,d,15,"r-l:nix.g64":gosub100
46 open15,d,15,"r-l:out.g64":gosub100
47 open15,d,15,"r-s:out2.g64":gosub100
48 open15,d,15,"r-z":gosub100
50 end
100 get#15,a$:print a$;:if st=0 then 100
110 close15:return
