#pragma once

#include "ofxTimeMeasurements.h"

#ifndef TIME_MEASUREMENTS_DISABLED
#include <algorithm>
#include <chrono>
#include <thread>

class TimingChecks{
public:
	void start(){
		if(running || !TIME_SAMPLE_GET_ENABLED()) return;
		running = true;
		updateCount = 0;
		failure.clear();
		status = "Checking timers...";

		// Exercise all 24 stop orders with the same names on two threads.
		std::string workerFailure;
		std::thread worker([&]{ workerFailure = checkStopOrders(); });
		auto mainFailure = checkStopOrders();
		worker.join();
		if(!mainFailure.empty()) fail("main thread: " + mainFailure);
		if(!workerFailure.empty()) fail("worker thread: " + workerFailure);

		TS_START_NIF("check load");
		loadStarted = Clock::now();
	}

	void update(){
		if(!running) return;
		if(!TIME_SAMPLE_GET_ENABLED()){
			running = false;
			status = "Checks canceled (timers disabled)";
			return;
		}

		auto * timings = TIME_SAMPLE_GET_INSTANCE();
		++updateCount;
		if(updateCount == 1){
			timings->startMeasuring("check upload", false);
			uploadStarted = Clock::now();
		}
		if(updateCount <= 120){
			// A new short timer runs inside both long timers, even as the first one ends.
			TS_START_ACC_NIF("check callback");
			if(updateCount == 120){
				const auto end = Clock::now();
				checkElapsed("load", end - loadStarted, TS_STOP_NIF("check load"));
			}
			if(TS_STOP_ACC_NIF("check callback") <= 0) fail("callback timer did not stop");
		}else{
			const auto end = Clock::now();
			checkElapsed("upload", end - uploadStarted, timings->stopMeasuring("check upload", false));
			running = false;
			if(failure.empty()){
				status = "Timer checks passed";
				ofLogNotice("TimingChecks") << "Passed all 24 stop orders on two threads, name reuse and 120 updates of overlap";
			}
		}
	}

	void benchmark(){
		if(!TIME_SAMPLE_GET_ENABLED()) return;
		constexpr int pairs = 10000;
		TS_START_NIF("check overhead");
		TS_STOP_NIF("check overhead");
		const auto start = Clock::now();
		for(int i = 0; i < pairs; ++i){
			TS_START_NIF("check overhead");
			TS_STOP_NIF("check overhead");
		}
		const double ns = std::chrono::duration<double, std::nano>(Clock::now() - start).count() / pairs;
		overhead = ofToString(ns, 1) + " ns per start/stop pair";
		ofLogNotice("TimingChecks") << overhead << " (mean of " << pairs << " pairs)";
	}

	std::string status;
	std::string overhead;

private:
	using Clock = std::chrono::steady_clock;
	Clock::time_point loadStarted, uploadStarted;
	bool running = false;
	int updateCount = 0;
	std::string failure;

	static std::string checkStopOrders(){
		const std::vector<std::string> names = {"check A", "check B", "check C", "check D"};
		auto order = names;
		do{
			for(const auto & name : names) TS_START_NIF(name);
			std::string missed;
			for(const auto & name : order){
				if(TS_STOP_NIF(name) <= 0 && missed.empty()) missed = name;
			}
			if(!missed.empty()) return missed + " did not stop in order " + ofJoinString(order, ", ");
		}while(std::next_permutation(order.begin(), order.end()));
		return "";
	}

	void checkElapsed(const std::string & name, Clock::duration elapsed, float measuredMs){
		// Both reference timestamps are inside the measured interval.
		const double minimumMs = std::chrono::duration<double, std::milli>(elapsed).count();
		if(measuredMs <= 0 || measuredMs + 0.01 < minimumMs){
			fail(name + " measured " + ofToString(measuredMs, 2) + " ms, expected at least " + ofToString(minimumMs, 2) + " ms");
		}
	}

	void fail(const std::string & reason){
		if(!failure.empty()) return;
		failure = reason;
		status = "Timer check FAILED (see log)";
		ofLogError("TimingChecks") << reason << " at update " << updateCount;
	}
};
#endif
