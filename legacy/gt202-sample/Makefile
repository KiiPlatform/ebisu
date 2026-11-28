all:
	mkdir -p custom/tio
	cp ../../core/src/*.c custom/tio
	cp ../../core/src/*.h custom/tio
	cp ../../core/include/*.h custom/tio
	cp ../../jkii/src/*.c custom/tio
	cp ../../jkii/src/*.h custom/tio
	cp ../../jkii/include/*.h custom/tio
	mkdir -p custom/tio/coreJSON
	cp ../../jkii/libs/coreJSON/*.c custom/tio/coreJSON
	cp ../../jkii/libs/coreJSON/*.h custom/tio/coreJSON
	cp ../../khc/src/*.c custom/tio
	cp ../../khc/src/*.h custom/tio
	cp ../../khc/include/*.h custom/tio
	cp ../../kmqtt/src/*.c custom/tio
	cp ../../kmqtt/src/*.h custom/tio
	cp ../../kmqtt/include/*.h custom/tio
	cp ../../kii/*.c custom/tio
	cp ../../kii/*.h custom/tio
	cp ../../kii/include/*.h custom/tio
	cp ../../tio/*.c custom/tio
	cp ../../tio/*.h custom/tio
	cp ../../tio/include/*.h custom/tio
	sh ../../version/ebisu_version.sh custom/tio/ebisu_version.h
	cp ./*.c custom
	cp ./*.h custom

clean:
	rm -rf custom

.PHONY: all
