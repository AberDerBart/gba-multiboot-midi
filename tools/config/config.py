import serial
import argparse
import math
from proto import serial_pb2

def encode(msg):
    encoded = b'\xfe\xfe'
    for b in msg:
        if b in (0xfe, 0xfd, 0xfc):
            encoded += b'\xfc'
        encoded += bytes([b])
    encoded += b'\xfd'
    return encoded

def decode(ser):
    esc = False
    started = False
    buffer = b''
    while(True):
        b = ser.read(1)
        if b == b'':
            print("Read timed out")
            return None 
        if esc:
            esc = False
            if started:
                buffer += b
            continue

        if b == b'\xfc':
            esc = True
            continue

        if b == b'\xfe':
            started = True
            buffer = b''
            continue

        if started and b == b'\xfd':
            return buffer

def send_request(ser, req):
    ser.reset_input_buffer()
    ser.write(encode(req.SerializeToString()))
    ser.flush()
    
    rawResp = decode(ser)
    if not rawResp:
        return None
    resp = serial_pb2.Response()
    resp.ParseFromString(rawResp)
    return resp

def upload(ser, filename):
    f = open(filename, 'rb')
    data = f.read()
    f.close()

    nChunks = math.ceil(len(data) / 4096) 
    if nChunks < 1:
        print("Empty file")
        return False

    for i in range(nChunks):
        req = serial_pb2.Request()
        req.upload.block = data[i*4096:(i+1)*4096]
        if (i == 0):
            req.upload.reset = True
            req.upload.total_size = len(data)
        resp = send_request(ser, req)
        if not resp:
            print("No response")
            return False
        if resp.upload.error_code != 0:
            print(f'Upload failed at chunk {i} with error code {resp.upload.error_code}: {resp.upload.error_msg}')
            return False
        if i == nChunks - 1 and not resp.upload.done:
            print(f'Upload did not finish')
            return False

    return True


def boot(ser):
    return False


def main():
    parser = argparse.ArgumentParser(
        prog="Upload",
        description="Uploads a GBA ROM to the Pico",
    )

    parser.add_argument('-p', '--port', required=True)

    subParsers = parser.add_subparsers(required=True, dest="cmd")

    uploadParser = subParsers.add_parser("upload")
    uploadParser.add_argument("filename")

    subParsers.add_parser("boot")

    args = parser.parse_args()

    ser = serial.Serial(args.port, 115200, timeout=1)

    success = False

    if args.cmd == "upload":
        success = upload(ser, args.filename)
    if args.cmd == "boot":
        success = boot(ser)
    
    ser.close()

    if not success:
        exit(-1)
    exit(0)


if __name__ == '__main__':
    main()
