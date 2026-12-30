package main

import (
	"config/pb"
	"errors"
	"fmt"
	"time"

	"go.bug.st/serial"
	"google.golang.org/protobuf/proto"
)

const (
	START_BYTE byte = 254
	END_BYTE   byte = 253
	ESC_BYTE   byte = 252
)

type SerialClient struct {
	port serial.Port
}

func NewSerialClient(portName string) (*SerialClient, error) {
	port, err := serial.Open(portName, &serial.Mode{
		BaudRate: 115200,
		DataBits: 8,
		Parity:   serial.NoParity,
		StopBits: serial.OneStopBit,
	})
	if err != nil {
		return nil, fmt.Errorf("Error opening serial port: %w", err)
	}

	port.SetReadTimeout(time.Minute)

	return &SerialClient{
		port: port,
	}, nil
}

func (c *SerialClient) Close() error {
	return c.port.Close()
}

func (c *SerialClient) SendPackage(payload []byte) error {
	// estimate message size with some overhead to avoid memory reallocation
	msg := make([]byte, 0, len(payload)+len(payload)/50+3)
	msg = append(msg, START_BYTE, START_BYTE)
	for _, b := range payload {
		if b == START_BYTE || b == END_BYTE || b == ESC_BYTE {
			// escape framing bytes
			msg = append(msg, ESC_BYTE)
		}
		msg = append(msg, b)
	}
	msg = append(msg, END_BYTE)

	_, err := c.port.Write(msg)
	if err != nil {
		return err
	}

	return c.port.Drain()
}

func (c *SerialClient) ReadPackage() ([]byte, error) {
	// start at arbitraty size that will probably fit the message
	payload := make([]byte, 0, 1024)

	started := false
	esc := false
	buffer := []byte{0}
	for {
		bytesRead, err := c.port.Read(buffer)
		if err != nil {
			return nil, err
		}
		if bytesRead == 0 {
			return nil, errors.New("timed out")
		}

		if buffer[0] == ESC_BYTE && !esc {
			esc = true
			continue
		}

		if buffer[0] == START_BYTE && !esc {
			payload = make([]byte, 0, 1024)
			started = true
			continue
		}

		if !started {
			// ignore any bytes that arrive before the started byte
			esc = false
			continue
		}

		if esc {
			payload = append(payload, buffer[0])
			esc = false
			continue
		}
		if buffer[0] == END_BYTE {
			return payload, nil
		}
		payload = append(payload, buffer[0])
	}
}

func (c *SerialClient) ExchangePB(req proto.Message, resp *pb.Response) error {
	if err := c.port.ResetInputBuffer(); err != nil {
		return err
	}

	msg, err := proto.Marshal(req)
	if err != nil {
		return err
	}
	if err := c.SendPackage(msg); err != nil {
		return err
	}

	for {
		msgResp, err := c.ReadPackage()
		if err != nil {
			return err
		}

		if err := proto.Unmarshal(msgResp, resp); err != nil {
			return err
		}

		switch r := resp.Msg.(type) {
		case *pb.Response_GenericError:
			return errors.New(r.GenericError.Msg)
		case *pb.Response_Debug:
			fmt.Println(r.Debug)
		default:
			return nil
		}
	}
}
