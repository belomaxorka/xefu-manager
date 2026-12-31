"""Package our title name and a small original slider icon with the SDK tool."""
import sys,zlib,struct
from pathlib import Path
sys.path.insert(0,str(Path.home()/'xsdk/tools'))
import elf2xex as sdk

def icon():
    def pixel(x,y):
        c=(10,26,38,255)
        if (max(0,abs(2*x-63)-41)**2+max(0,abs(2*y-63)-41)**2)>21**2:return bytes(4)
        for cy,cx,fill in [(22,39,(74,239,178,255)),(42,24,(108,194,255,255))]:
            if (max(0,abs(x-32)-12)**2+(y-cy)**2)<=64:c=fill
            if (x-cx)**2+(y-cy)**2<=36:c=(10,26,38,255)
            if (x-cx)**2+(y-cy)**2<=16:c=(249,255,255,255)
        return bytes(c)
    def block(k,b):
        return struct.pack('>I',len(b))+k+b+struct.pack('>I',zlib.crc32(k+b))
    pixels=b''.join(b'\0'+b''.join(pixel(x,y) for x in range(64)) for y in range(64))
    return b'\x89PNG\r\n\x1a\n'+block(b'IHDR',struct.pack('>IIBBBBB',64,64,8,6,0,0,0))+block(b'IDAT',zlib.compress(pixels,9))+block(b'IEND',b'')
old=sdk.title_database
def database(name):
    raw=old(name)
    magic,v,n,k,m,f=struct.unpack_from('>4sIIIII',raw)
    assert (magic,n,k,m,f)==(b'XDBF',2,2,1,1)
    entries=raw[24:60];body=raw[68:]
    png=icon()
    entries+=struct.pack('>HQII',2,0x8000,len(body),len(png))
    body+=png
    return struct.pack('>4sIIIII',magic,v,n+1,k+1,m,f)+entries+struct.pack('>II',len(body),0xffffffff-len(body))+body
sdk.title_database=database
# Declare internet socket access for this title at build time. Mbed TLS
# authenticates GitHub with the bundled CA store, including the host name.
INTERNET_SOCKET_CAPABILITY = 0x40
sdk.SYSTEM_HANDLE_GAMEPAD_DISCONNECT |= INTERNET_SOCKET_CAPABILITY
sys.exit(sdk.main())
