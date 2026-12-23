# An Ubuntu 24.04 toolbox / distrobox that matches the GitHub Actions runner.
# See tools/box.sh. BOX=toolbox|distrobox picks the tool (default: whichever
# is installed, toolbox first). Included by the Makefile.
.PHONY: box-setup box-shell box-test box-package box-validate deliver
box-setup:
	@sh tools/box.sh setup
box-shell:
	@sh tools/box.sh shell
# The CI "Host tests" job.
box-test:
	@sh tools/box.sh test
# The CI "PS4 package" job: the test package, copied to dist/.
box-package:
	@sh tools/box.sh package
# make validate on the package built by box-package / make.
box-validate:
	@sh tools/box.sh validate

# Send the package to a console over FTP (GoldHEN / HEN FTP payload running).
#   make deliver TARGET_HOST=192.168.1.106
# TARGET_IP (the address connected to, default TARGET_HOST), TARGET_PORT and
# TARGET_DIR (folder on the console) can be overridden. Builds first, then
# uploads the newest dist/*.pkg; install it from the console afterwards.
TARGET_IP ?= $(TARGET_HOST)
TARGET_PORT ?= 2121
TARGET_DIR ?= /data/pkg
.PHONY: deliver-check
deliver-check:
	@test -n "$(TARGET_IP)" || { echo "Set TARGET_HOST=<console address> (optionally TARGET_IP, TARGET_PORT, TARGET_DIR)"; exit 1; }
deliver: deliver-check box-package
	@pkg=$$(ls -t dist/*.pkg | head -n 1); \
	echo "Uploading $$pkg to ftp://$(TARGET_IP):$(TARGET_PORT)$(TARGET_DIR)/"; \
	curl --fail --ftp-create-dirs --connect-timeout 10 -T "$$pkg" "ftp://$(TARGET_IP):$(TARGET_PORT)$(TARGET_DIR)/$$(basename "$$pkg")" \
	&& echo "Delivered. Install it from the console's package installer."
