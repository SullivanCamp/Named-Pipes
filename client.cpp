`// client.cpp
/*
	Original author of the starter code
    Tanzir Ahmed
    Department of Computer Science & Engineering
    Texas A&M University
    Date: 2/8/20

	Please include your Name, UIN, and the date below
	Name: Sullivan Irons-Camp
	UIN:532002177
	Date:09/26/2025
*/

#include "common.h"
#include "FIFORequestChannel.h"

#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <chrono>
#include <iomanip>
#include <vector>
#include <cstdio>

using namespace std;

void spawn_server_if_needed(int buffercapacity, pid_t &child_pid) {
	child_pid = fork();
	if (child_pid < 0) {
		EXITONERROR("fork");
	}
	if (child_pid == 0) {

		vector<string> args;
		args.push_back(string("./server"));
		if (buffercapacity != MAX_MESSAGE) {
			args.push_back(string("-m"));
			args.push_back(to_string(buffercapacity));
		}
		vector<char*> argv;
		for (auto &s : args) argv.push_back(const_cast<char*>(s.c_str()));
		argv.push_back(NULL);

		execvp(argv[0], argv.data());
		EXITONERROR("execvp server");
	}
}

int main (int argc, char *argv[]) {
	int opt;
	int p = -1;
	double t = 0.0;
	int e = 1;
	string filename = "";
	bool newchannel = false;
	int buffercapacity = MAX_MESSAGE;

	// parse options: p:t:e:f:m:c
	while ((opt = getopt(argc, argv, "p:t:e:f:m:c")) != -1) {
		switch (opt) {
			case 'p':
				p = atoi(optarg);
				break;
			case 't':
				t = atof(optarg);
				break;
			case 'e':
				e = atoi(optarg);
				break;
			case 'f':
				filename = optarg;
				break;
			case 'm':
				buffercapacity = atoi(optarg);
				if (buffercapacity <= 0) buffercapacity = MAX_MESSAGE;
				break;
			case 'c':
				newchannel = true;
				break;
			default:
				cerr << "Unknown option " << char(opt) << endl;
				break;
		}
	}

	// 1) spawn server as child process (autograder requires this)
	pid_t server_pid = -1;
	spawn_server_if_needed(buffercapacity, server_pid);

	// 2) open control channel
	FIFORequestChannel *chan = new FIFORequestChannel("control", FIFORequestChannel::CLIENT_SIDE);
	FIFORequestChannel *active_chan = chan;
	vector<FIFORequestChannel*> opened_channels;
	opened_channels.push_back(chan);

	// 3) handle NEWCHANNEL if requested
	if (newchannel) {
		MESSAGE_TYPE m = NEWCHANNEL_MSG;
		chan->cwrite(&m, sizeof(MESSAGE_TYPE));
		char buf[1024];
		int n = chan->cread(buf, sizeof(buf));
		if (n <= 0) {
			cerr << "Failed to create new channel" << endl;
		} else {
			string new_name(buf);
			FIFORequestChannel *data_chan = new FIFORequestChannel(new_name, FIFORequestChannel::CLIENT_SIDE);
			active_chan = data_chan;
			opened_channels.push_back(data_chan);
		}
	}

	auto send_quit = [](FIFORequestChannel *ch) {
		MESSAGE_TYPE q = QUIT_MSG;
		ch->cwrite(&q, sizeof(MESSAGE_TYPE));
	};

	// If filename provided, do file transfer
	if (!filename.empty()) {
		struct stat st;
		if (stat("received", &st) == -1) {
			mkdir("received", 0700);
		}

		filemsg fm_size(0, 0);
		int buflen = sizeof(filemsg) + filename.size() + 1;
		char *buf = new char[buflen];
		memcpy(buf, &fm_size, sizeof(filemsg));
		strcpy(buf + sizeof(filemsg), filename.c_str());
		active_chan->cwrite(buf, buflen);
		delete[] buf;

		__int64_t filesize = 0;
		int r = active_chan->cread(&filesize, sizeof(__int64_t));
		if (r <= 0) {
			cerr << "Failed to read file size for " << filename << endl;
			for (auto ch : opened_channels) send_quit(ch);
			if (server_pid > 0) waitpid(server_pid, NULL, 0);
			return 1;
		}

		cout << "File: " << filename << " size: " << filesize << " bytes\n";

		string outpath = "received/" + filename;
		FILE *out = fopen(outpath.c_str(), "wb");
		if (!out) {
			EXITONERROR("fopen output file");
		}

		__int64_t offset = 0;
		auto start = chrono::steady_clock::now();
		while (offset < filesize) {
			int to_read = (int)std::min<__int64_t>(buffercapacity, filesize - offset);
			filemsg fm(offset, to_read);
			int plen = sizeof(filemsg) + filename.size() + 1;
			char *req = new char[plen];
			memcpy(req, &fm, sizeof(filemsg));
			strcpy(req + sizeof(filemsg), filename.c_str());
			active_chan->cwrite(req, plen);
			delete[] req;

			char *rbuf = new char[to_read];
			int got = 0;
			while (got < to_read) {
				int nr = active_chan->cread(rbuf + got, to_read - got);
				if (nr <= 0) {
					cerr << "Error reading file chunk from server\n";
					fclose(out);
					delete[] rbuf;
					for (auto ch : opened_channels) send_quit(ch);
					if (server_pid > 0) waitpid(server_pid, NULL, 0);
					return 1;
				}
				got += nr;
			}
			size_t w = fwrite(rbuf, 1, got, out);
			if ((int)w != got) {
				EXITONERROR("fwrite");
			}
			delete[] rbuf;
			offset += got;
		}
		auto end = chrono::steady_clock::now();
		chrono::duration<double> elapsed = end - start;
		cout << "Transfer complete. Time: " << elapsed.count() << " sec. Throughput: "
			 << ((double)filesize / (1024.0*1024.0) / elapsed.count()) << " MB/s\n";

		fclose(out);
	}
else if (p != -1) {
    bool single_point = false;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "-e") == 0) {
            single_point = true;
        }
    }
    if (single_point) {
        datamsg dm(p, t, e);
        active_chan->cwrite(&dm, sizeof(datamsg));
        double answer;
        active_chan->cread(&answer, sizeof(double));
        cout << "For person " << p << ", at time " << fixed << setprecision(3) << t
             << ", the value of ecg " << e << " is " << answer << endl;
    } else {
        FILE *out = fopen("x1.csv", "w");
        if (!out) EXITONERROR("fopen x1.csv");

        for (int i = 0; i < 1000; ++i) {
            double seconds = i * 0.004;
            datamsg dm1(p, seconds, 1);
            active_chan->cwrite(&dm1, sizeof(datamsg));
            double ecg1;
            active_chan->cread(&ecg1, sizeof(double));

            datamsg dm2(p, seconds, 2);
            active_chan->cwrite(&dm2, sizeof(datamsg));
            double ecg2;
            active_chan->cread(&ecg2, sizeof(double));

            fprintf(out, "%.3f,%.3f,%.3f\n", seconds, ecg1, ecg2);
        }
        fclose(out);
        cout << "Wrote first 1000 points to x1.csv\n";
    }
}

	else if (p != -1) {
		datamsg dm(p, t, e);
		char dbuf[sizeof(datamsg)];
		memcpy(dbuf, &dm, sizeof(datamsg));
		active_chan->cwrite(dbuf, sizeof(datamsg));
		double answer;
		active_chan->cread(&answer, sizeof(double));
		cout << "For person " << p << ", at time " << fixed << setprecision(3) << t
			 << ", the value of ecg " << e << " is " << answer << endl;
	}
	else {
		cerr << "No action requested. Use -p (patient) and optionally -t -e, or -f <filename>.\n";
	}

	for (auto ch : opened_channels) {
		send_quit(ch);
	}

	if (server_pid > 0) {
		int status = 0;
		waitpid(server_pid, &status, 0);
	}

	for (auto ch : opened_channels) delete ch;

	
	return 0;
}
