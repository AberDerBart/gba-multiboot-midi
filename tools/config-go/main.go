package main

import (
	"context"
	"fmt"
	"os"

	"github.com/urfave/cli/v3"
)

func main() {
	cmd := cli.Command{
		Name:  "config-gba-midi",
		Usage: "configures the GBA MIDI bridge",
		Flags: []cli.Flag{
			&cli.StringFlag{
				Name:     "port",
				Aliases:  []string{"p"},
				Required: true,
				Usage:    "the serial port to connect to",
			},
		},
		Commands: []*cli.Command{
			{
				Name:        "upload",
				Action:      UploadAction,
				Description: "uploads a ROM to the bridge",
				Arguments: []cli.Argument{&cli.StringArg{
					Name:      "file",
					UsageText: "the ROM file to upload to the bridge",
					Required:  true,
				}},
			},
			{
				Name:        "boot",
				Action:      BootAction,
				Description: "boots the gameboy (it needs to be turned on after sending this command)",
			},
		},
	}

	if err := cmd.Run(context.Background(), os.Args); err != nil {
		fmt.Fprintf(os.Stderr, "%s\n", err.Error())
		os.Exit(-1)
	}
}
