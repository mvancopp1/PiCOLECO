	'
	' Test for multiplication/division/modulo/READ/DATA (for CVBasic)
	'
	' by Oscar Toledo G.
	' https://nanochess.org/
	'
	' Creation date: Feb/29/2024.
	'
  ' Mute SGM audio if installed
  out 80,8
  out 81,0
  out 80,9
  out 81,0
  out 80,10
  out 81,0

  poke $f006,6 ' Skip Splash? 121=y  = yes!
  for i=0 to 3:wait:next i
  do
    status = peek($A000)
  loop while status=0

  if (status <> 121) then
    MODE 1
    SCREEN DISABLE
    DEFINE VRAM PLETTER $0000,$1800,image_bitmap
    DEFINE VRAM PLETTER $2000,$1800,image_color
    SCREEN ENABLE
      
loop:
    GOSUB reset_sound
    for A=1 to 2 
      IF A=1 THEN #C=477
      IF A=2 THEN #C=239
      SOUND 0,#C,11
      SOUND 1,(#C+1)/2,5
      SOUND 2,#C*2,8
      SOUND 3,6000,10 ' Slow decay, single shot \______
      FOR #D = 1 TO 20
        wait 
      NEXT #D
    NEXT A
    for #D=1 to 7
      wait
    NEXT #D

    GOSUB reset_sound
    for i=0 to 90
      WAIT
    Next i   
  end if

  MODE 2
  ' Make a reverse font
	FOR #c = $000 TO $3ff
		d = VPEEK(#c)
		d = d XOR $ff 
		VPOKE #c+$400,d 
	NEXT #c
    FOR #c = $800 TO $cff
		d = VPEEK(#c)
		d = d XOR $ff
		VPOKE #c+$400,d 
	NEXT #c
	   FOR #c = $1000 TO $13ff
		d = VPEEK(#c)
		d = d XOR $ff
		VPOKE #c+$400,d 
	NEXT #c

  DEFINE CHAR 128,8,riga
  DEFINE COLOR 128,8,riga_color
  DEFINE CHAR 0,1,char0

  startup_count = 0
inizio:
  while (peek($A000)<>1) and (startup_count < 120)
    poke ($f001),1 ' read dir
      for i=0 to 3:wait:next i
    startup_count = startup_count+1
	wend

  if (startup_count = 120) then
    GOSUB setup_screen
  	FOR c = 3 TO 22
   	  vpoke $1800+32*c,129
	    vpoke $1800+32*c+31,129
  	  WAIT
	  NEXT c
	
    VPOKE $1800+32*23,132
    VPOKE $1800+32*23+31,133
    print at (12 * 32) + 6, "Waiting for directory"
    print at (13 * 32) + 8, "list to load..."
    while (peek($A000)<>1)
      poke ($f001),1 ' read dir
      for i=0 to 3:wait:next i
    wend
  end if

newdir:
    GOSUB setup_screen
    totfile=0
  	FOR c = 3 TO 22
      for i = 1 to 30
	  vpoke $1800+32*c,129
		vpoke $1800+32*c+i, peek($A003+((c-3)*32)+i-1)
	  next i 
	  if peek($A003+(32*(c-3)))>0 then totfile=totfile+1
	  vpoke $1800+32*c+31,129
	  if peek($A400+(c-3))=1 then 
	  end if
	  WAIT
	NEXT c
	
   VPOKE $1800+32*23,132
   FOR c= 1 TO 30
     VPOKE $1800+32*23+c,128
   NEXT c 
   VPOKE $1800+32*23+31,133
 
   numfile=1
   numfileold=0
 scegli:
   for c=1 to 10
     WAIT
   next c 
   
   for i=1 to 30
      d#=vpeek($1800+i+((numfile+2)*32))
      vpoke $1800+i+((numfile+2)*32),d#+128
	'  vpoke($1800+32*c+1),65+numfile
   NEXT i	  
    for i=1 to 30
      d#=vpeek($1800+i+((numfileold+2)*32))
      if numfileold<>0 then vpoke $1800+i+((numfileold+2)*32),d#-128
   NEXT i	 
   print at 32*23+1,"Bn1=Sel"
   print at 32*23+9,"Bn2=PvDir"
   print at 32*23+19,"L=PvPg"
   print at 32*23+26,"R=NxPg"

 get_input:  
  c=cont
  k=cont.key
  while c=0 and k=15
	wait 
	c=cont
  k=cont.key
    print at 32*23+20,c 
 WEND
  sound 0,120,5
  WAIT
  sound 0,0,0 
  
  if (k=15) then
   if (c=cont.button2) then goto updir
   if (c=cont.button) then goto rungame
   if (c=cont.left)  THEN goto prevpage
   if (c=cont.down) and (numfile<totfile) THEN numfileold=numfile:numfile=numfile+1:goto scegli
   if (c=cont.right)  THEN goto nextpage
   if (c=cont.up) and (numfile>1) THEN numfileold=numfile:numfile=numfile-1:goto scegli
  else
   if (k=10) THEN goto settings_screen
  end if

   c=0
   k=15
   goto get_input
    
nextpage:
   poke $A000,0 ' wait for goto
   poke $f003,3 ' next page
   print at 32*23,"--> Next Page"
   for i=0 to 3:wait:next i
   while peek($A000)<>1:wend
 
   goto newdir
   
prevpage:
   poke $f004,4 ' prev page
   print at 32*23,"--> Prev Page"
   for i=0 to 3:wait:next i
   while peek($A000)<>1:wend
   
   goto newdir
  
updir:
   poke $f005,5 ' up Dir
   print at 32*23,"--> Up DIR"
   for i=0 to 3:wait:next i
   while peek($A000)<>1:wend
   goto newdir

rungame:  
  CLS  
  poke $f100+numfile,numfile ' file to run
  poke $f002,2 ' run file
  if peek($A400+numfile-1)=1 then  ' is opendir
  print at 32*23,"--> Open DIR"
  for i=0 to 3:wait:next i
  while peek($A000)<>1:wend
  goto newdir
  end IF
  ' else is run game
  
  print at 32*4,"Loading ROM:"
  for i=0 to 255
	vpoke $1800+32*5+i, peek($A003+i)
  next i
  for i=1 to 32
  border i
  wait
  next i
  
   for i=0 to 5
	 border i
	 wait
   next i
 
    cls

   WHILE 1:WEND
   
reset_sound:    PROCEDURE
      SOUND 0,,0
      SOUND 1,,0
      SOUND 2,,0
      SOUND 3,,0
    RETURN
    END

setup_screen: PROCEDURE
   cls
   BORDER 4
   
   VPOKE $1800,130
   FOR c= 1 TO 30
     VPOKE $1800+c,128
   NEXT c 
   VPOKE $1800+31,131
   VPOKE $1800+32,129
   VPOKE $1800+63,129
   VPOKE $1800+64,135
   
   FOR c= 1 TO 30
     VPOKE $1800+64+c,128
   NEXT c 
   VPOKE $1800+95,134
   wait
   wait
   print at 34+11,"PiCOLECO     *=CFG"
   wait
   wait
   return
   END

settings_screen:
   cls
   BORDER 4
  poke $f007,7 
  for i=0 to 6:wait:next i
   do
    status = peek($A000)
   loop while status=0
   if ((status and $80) = $80) then skipSplash = 255
   if ((status and $40) = $40) then restartCart = 255
   if ((status and $20) = $20) then skipSaveCartData = 255
   if ((status and $01) = $01) then displaysave = 255
  
   VPOKE $1800,130
   FOR c= 1 TO 30
     VPOKE $1800+c,128
   NEXT c 
   VPOKE $1800+31,131
   VPOKE $1800+32,129
   VPOKE $1800+63,129
   VPOKE $1800+64,135
   
   FOR c= 1 TO 30
     VPOKE $1800+64+c,128
   NEXT c 
   VPOKE $1800+95,134
   FOR c = 3 TO 22
    vpoke $1800+32*c,129
    vpoke $1800+32*c+31,129
    WAIT
   NEXT c

   VPOKE $1800+32*23,132
   FOR c= 1 TO 30
     VPOKE $1800+32*23+c,128
   NEXT c 
   VPOKE $1800+32*23+31,133
   print at 34+6,"PiCOLECO Settings "
   print at 3*32+2+8,"#=Save, *=Exit"
   print at 23*32+2+12,"v3.21M"
   print at 7*32+2,"Press # to toggle:"
redraw_settings:
   print at 8*32+2,"1 = Skip Splash Screen: "
    if (skipSplash=255) then print at 8*32+30,"Y" else print at 8*32+30,"N"
   print at 9*32+2,"2 = Restart with Last Cart: "
    if (restartCart=255) then print at 9*32+30,"Y" else print at 9*32+30,"N"
   if (displaysave=255) then
      print at 10*32+2,"3 = Skip Saving Cart Data: "
      if (skipSaveCartData=255) then print at 10*32+30,"Y" else print at 10*32+30,"N"
   end if
   for i=0 to 30:wait:next i
settings_loop:
   do 
    k=cont.key
   loop while k=15

  sound 0,120,5
  WAIT
  sound 0,0,0 

  if (k=1) then gosub toggle_splash_setting : goto redraw_settings
   if (k=2) then gosub toggle_cart_setting : goto redraw_settings
   if (k=3) then gosub toggle_savecartdata_setting : goto redraw_settings
   if (k=10) then goto newdir
   if (k=11) then gosub save_settings : goto redraw_settings
   goto settings_loop
   goto newdir

toggle_splash_setting: PROCEDURE
   if (skipSplash=255) then skipSplash=0 else skipSplash=255
   print at 32*22+2,"Not Saved!          "
   return
END

toggle_cart_setting: PROCEDURE
   if (restartCart=255) then restartCart=0 else restartCart=255
   print at 32*22+2,"Not Saved!          "
   return
END

toggle_savecartdata_setting: PROCEDURE
   if (skipSaveCartData=255) then skipSaveCartData=0 else skipSaveCartData=255
   print at 32*22+2,"Not Saved!          "
   return
END

save_settings: PROCEDURE
   value = 0
   if (skipSplash=255) then value = value OR $80
   if (restartCart=255) then value = value OR $40
   if (skipSaveCartData=255) then value = value OR $20
   poke $f100 + value, value
   poke $f008, 8 ' save settings
   print at 32*22+2,"Settings Saved!     "
   return
END

char0:
DATA BYTE $00,$00,$00,$00,$00,$00,$00,$00
BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "........"

riga:
DATA BYTE $00,$00,$00,$ff,$00,$00,$00,$00
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."

BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "....XXXX"
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."

BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "XXXXX..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."

BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....XXXX"
BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "........"

BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "XXXXX..."
BITMAP "........"
BITMAP "........"
BITMAP "........"
BITMAP "........"

BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "XXXXX..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."

BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....XXXX"
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."
BITMAP "....X..."

riga_color:
DATA BYTE $a4,$a4,$a4,$a4,$a4,$a4,$a4,$a4
DATA BYTE $a4,$a4,$a4,$a4,$a4,$a4,$a4,$a4
DATA BYTE $a4,$a4,$a4,$a4,$a4,$a4,$a4,$a4
DATA BYTE $a4,$a4,$a4,$a4,$a4,$a4,$a4,$a4
DATA BYTE $a4,$a4,$a4,$a4,$a4,$a4,$a4,$a4
DATA BYTE $a4,$a4,$a4,$a4,$a4,$a4,$a4,$a4
DATA BYTE $a4,$a4,$a4,$a4,$a4,$a4,$a4,$a4
DATA BYTE $a4,$a4,$a4,$a4,$a4,$a4,$a4,$a4


saved_string:
	DATA BYTE "Test string",0

    include "cv_logo.bas"

