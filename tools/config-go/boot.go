package main

import (
	"config/pb"
	"context"
	"errors"
	"fmt"

	"github.com/urfave/cli/v3"
)

func BootAction(ctx context.Context, c *cli.Command) error {
	client, err := NewSerialClient(c.String("port"))
	if err != nil {
		return err
	}
	defer client.Close()

	return Boot(ctx, client)
}

func Boot(ctx context.Context, client *SerialClient) error {
	req := pb.Request{
		Msg: &pb.Request_Boot{},
	}
	resp := pb.Response{}

	if err := client.ExchangePB(&req, &resp); err != nil {
		return err
	}

	return handleBootResponse(&resp)
}

func handleBootResponse(resp *pb.Response) error {
	switch r := resp.Msg.(type) {
	case *pb.Response_GenericError:
		return errors.New(r.GenericError.Msg)
	case *pb.Response_Boot:
		if r.Boot.Error != nil {
			return errors.New(r.Boot.Error.Msg)
		}
		return nil
	}
	return fmt.Errorf("unexpected response: %v", resp)
}
