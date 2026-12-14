// Build as the main.cpp of a desktop openFrameworks project with ofxTimeMeasurements.
#include "ofxTimeMeasurements.h"
#include "ofAppNoWindow.h"
#include <stdexcept>

void check(bool ok, const char * message){
	if(!ok) throw std::runtime_error(message);
}

void startLoad(){
	TIME_SAMPLE_START_NOIF("total");
	TIME_SAMPLE_START_NOIF("drawable");
}

void testOverlappingTimers(ofxTimeMeasurements & timings){
	timings.startMeasuring("long", false);
	timings.startMeasuring("middle", false);
	timings.startMeasuring("last", false);
	ofSleepMillis(1);
	check(timings.stopMeasuring("middle", false) > 0, "Could not stop the middle timer");
	for(int i = 0; i < 120; ++i){
		timings.startMeasuring("middle", false);
		ofEvents().notifyUpdate();
		ofEvents().notifyDraw();
		check(timings.stopMeasuring("middle", false) > 0, "Could not reuse a timer name");
	}
	check(timings.stopMeasuring("long", false) > 0, "Long timer lost its start");
	check(timings.stopMeasuring("last", false) > 0, "Last timer was disturbed");
}

int main(){
	ofSetupOpenGL(std::make_shared<ofAppNoWindow>(), 64, 64, OF_WINDOW);
	auto * timings = ofxTimeMeasurements::instance();
	timings->setAutoDraw(false);
	timings->setSavesSettingsOnExit(false);
	testOverlappingTimers(*timings);

	auto reload = ofEvents().keyPressed.newListener([](ofKeyEventArgs &){ startLoad(); });
	int step = 0;
	float drawable = 0, total = 0;
	auto update = ofEvents().update.newListener([&](ofEventArgs &){
		TS_START_ACC("loader");
			if(step == 0){
				timings->startMeasuring("upload", false);
			}else if(step == 1){
				drawable = TIME_SAMPLE_STOP_NOIF("drawable");
			}else if(step == 2){
				check(timings->stopMeasuring("upload", false) > 0, "Upload did not survive its enclosing scope");
				total = TIME_SAMPLE_STOP_NOIF("total");
			}
		TS_STOP_ACC("loader");
	});

	// First load starts without setup hooks. Reload starts inside an automatic event.
	startLoad();
	for(int run = 0; run < 2; ++run){
		if(run) ofEvents().notifyKeyPressed(' ');
		for(step = 0; step < 4; ++step){
			ofSleepMillis(1);
			ofEvents().notifyUpdate();
			check(timings->getLastDurationFor("loader") > 0, "Upload blocked the enclosing timer");
			ofEvents().notifyDraw();
		}
		check(drawable > 0 && total > drawable, "Load timers did not stop in separate updates");
		check(timings->getLastDurationFor("total") == total, "Total changed after stop");
		check(timings->getLastDurationFor("drawable") == drawable, "Drawable changed after stop");
	}

	TS_START_NIF("first");
	TS_START_NIF("second");
	ofSleepMillis(1);
	check(TS_STOP_NIF("first") > 0, "Overlapping timer could not stop first");
	check(TS_STOP_NIF("second") > 0, "Stopping first disturbed second");
}
