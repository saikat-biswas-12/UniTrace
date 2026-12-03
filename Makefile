CXX = g++

CXXFLAGS = -std=c++17 -O2 -Wall -Ibackend/include

LIBS = -lcpp-httplib -lsodium -lpqxx -lpq -lcurl -lcrypto -pthread

TARGET = backend/unitrace

SOURCE = backend/src/main.cpp backend/src/Database.cpp

all: $(TARGET)

$(TARGET): $(SOURCE)
	$(CXX) $(CXXFLAGS) $(SOURCE) -o $(TARGET) $(LIBS)

clean:
	rm -f $(TARGET)

run: $(TARGET)
	./$(TARGET)
