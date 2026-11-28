# setup build env

1. First, unzip openhsm, then execute ./run.sh in the terminal.
2. Enter [http://localhost:8080/](http://localhost:8080/) in the browser to open the HSM server, and click "Token Management" to manage tokens.
3. Open the code and modify the token in setup.sh, for example:
   export HSM_TOKEN='dc2bb143a28832603da0f176aba237f94698d656f3c43525cff186b2de947166'
   ![1782978723881](image/README/1782978723881.png)

```shell
source setup.sh
```

#The following operations are performed only during the first compilation:

#First, add the following files to the specified locations:
chip/rts3917/fw/build.js

- `jmake_git_all.sh` in the `third` folder
- `jmake_git_all.sh` in the `tools` folder
  ![1782978829419](image/README/1782978829419.png)

# build rts3917 sdk

```shell
# Trigger git to download third-party libraries, and check that the src directory in the third-party library contains content.

cd third
./jmake_git_all.sh
cd -

cd tools
./prepare_jmake_dirs.sh
cd -
# The above script only needs to be executed for the first time.

```

From the repository root, run the RTS3917N build entry point. It configures
Realtek SDK 5.3.1, prepares the public keys, builds the SDK, and packages the firmware.

```shell
./make_rts3917n.sh
```

To repackage firmware using an existing SDK build:

```shell
cd chip/rts3917/fw
jmake
```
