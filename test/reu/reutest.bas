1 rem kff2 reu commands test (r-i, r-l, r-s)
5 d=peek(186):print"kff2 device";d
10 c$="r-i":gosub100
20 c$="r-l:t.d64":gosub100
30 c$="r-i":gosub100
40 c$="r-s:out.d64":gosub100
50 c$="r-s:out.d64":gosub100
60 c$="r-s:@out.d64":gosub100
70 c$="r-s:/rtest/out.g64":gosub100
80 c$="r-l:nix.d64":gosub100
90 c$="r-z":gosub100
95 c$="r-s":gosub100
99 c$="r-i":gosub100:end
100 print c$;" -> ";:open15,d,15,c$
110 get#15,a$:print a$;:if st=0 then 110
120 close15:return
