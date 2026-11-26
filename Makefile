.PHONY: compile-std compile-v1 clean

compile-std:
	g++ -IC:/Users/User/OneDrive/Documents/GitHub/openETL/include -IC:/Users/User/OneDrive/Documents/GitHub/openCF/include src/antv2.cpp -o bin/antv2
compile-v1:
	g++ -IC:/Users/User/OneDrive/Documents/GitHub/openCF/include src/antv1.cpp -o bin/antv1
compile-all:
	g++ -IC:/Users/User/OneDrive/Documents/GitHub/openCF/include src/antv1.cpp -o bin/antv1
	g++ -IC:/Users/User/OneDrive/Documents/GitHub/openETL/include -IC:/Users/User/OneDrive/Documents/GitHub/openCF/include src/antv2.cpp -o bin/antv2
clean:
	if exist bin\antv1.exe del /Q bin\antv1.exe
	if exist bin\antv1 del /Q bin\antv1
	if exist bin\antv2.exe del /Q bin\antv2.exe
	if exist bin\antv2 del /Q bin\antv2