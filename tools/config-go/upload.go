package main

import (
	"config/pb"
	"context"
	"errors"
	"fmt"
	"os"

	"github.com/urfave/cli/v3"
)

const (
	CHUNK_SIZE = 4096

	MIN_ROM_LENGTH = 192
	MAX_ROM_LENGTH = 256 * 1024
)

func UploadAction(ctx context.Context, c *cli.Command) error {
	client, err := NewSerialClient(c.String("port"))
	if err != nil {
		return err
	}
	defer client.Close()

	romPath := c.StringArg("file")

	rom, err := os.ReadFile(romPath)
	if err != nil {
		return err
	}

	if err := Upload(ctx, client, rom); err != nil {
		return err
	}

	return nil
}

func Upload(ctx context.Context, client *SerialClient, rom []byte) error {
	if len(rom) < MIN_ROM_LENGTH {
		return fmt.Errorf("ROM is too small (min size: %d bytes)", MIN_ROM_LENGTH)
	}
	if len(rom) > MAX_ROM_LENGTH {
		return fmt.Errorf("ROM is too big (max size: %d bytes)", MAX_ROM_LENGTH)
	}

	for i := 0; i < len(rom); i += CHUNK_SIZE {
		uploadReq := &pb.Request_Upload{
			Upload: &pb.UploadReq{
				Block: rom[i:min(i+CHUNK_SIZE, len(rom))],
			},
		}
		if i == 0 {
			uploadReq.Upload.Reset_ = true
			uploadReq.Upload.TotalSize = int32(len(rom))
		}

		req := pb.Request{Msg: uploadReq}
		resp := pb.Response{}

		err := client.ExchangePB(&req, &resp)
		if err != nil {
			return err
		}

		if err := handleUploadResp(&resp, i+CHUNK_SIZE >= len(rom)); err != nil {
			return err
		}
	}

	return nil
}

func handleUploadResp(resp *pb.Response, isLastPackage bool) error {
	switch r := resp.Msg.(type) {
	case *pb.Response_GenericError:
		return errors.New(r.GenericError.Msg)
	case *pb.Response_Upload:
		if r.Upload.Error != nil {
			return fmt.Errorf("upload: %s", r.Upload.Error.Msg)
		}
		if r.Upload.Done && !isLastPackage {
			return errors.New("upload: received done flag prematurely")
		}
		if isLastPackage && !r.Upload.Done {
			return errors.New("upload: missing done flag")
		}
		return nil
	}
	return fmt.Errorf("unexpected response: %v", resp)
}
