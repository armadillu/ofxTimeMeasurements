/*
 *  ofxTimeMeasurements.cpp
 *  emptyExample
 *
 *  Created by Oriol Ferrer Mesià on 28/01/11.
 *  Copyright 2011 uri.cat. All rights reserved.
 *
 */

#include "ofxTimeMeasurements.h"
#include <algorithm>
#include <cmath>
#include <float.h>

#ifndef TIME_MEASUREMENTS_DISABLED

using namespace std;

static constexpr double nanosecondsPerMillisecond = 1000000.0;
static constexpr char cantDisableLabel[] = " CAN'T DISABLE!";

static bool isAutomaticTiming(const string & key){
	return key == TIME_MEASUREMENTS_SETUP_KEY || key == TIME_MEASUREMENTS_UPDATE_KEY ||
		key == TIME_MEASUREMENTS_DRAW_KEY || key == TIME_MEASUREMENTS_KEYPRESSED_KEY;
}

static uint64_t nowNanoseconds(){
	return std::chrono::duration_cast<std::chrono::nanoseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void addColoredQuad(ofMesh & mesh, float left, float top, float right, float bottom, const ofFloatColor & color){
	const auto first = static_cast<ofIndexType>(mesh.getNumVertices());
	mesh.addVertex({left, top, 0});
	mesh.addVertex({right, top, 0});
	mesh.addVertex({right, bottom, 0});
	mesh.addVertex({left, bottom, 0});
	for(int i = 0; i < 4; ++i){
		mesh.addColor(color);
	}
	if(mesh.getMode() == OF_PRIMITIVE_TRIANGLES){
		mesh.addTriangle(first, first + 1, first + 2);
		mesh.addTriangle(first, first + 2, first + 3);
	}
}

ofxTimeMeasurements* ofxTimeMeasurements::singleton = NULL;

ofxTimeMeasurements::TimeMeasurement::TimeMeasurement(){
	settings.visible = true;
	settings.enabled = true;
	life = 1.0f;
	accumulating = false;
	duration = 0;
	avgDuration = 0.0;
	isGL = false;
}


ofxTimeMeasurements::ofxTimeMeasurements(){

	currentFrameNum = 0;
	uiScale = 1.0;
	desiredFrameRate = 60.0f; //assume 60
	enabled = true;
	timeAveragePercent = 0.05;
	averaging = false;
	msPrecision = 1;
	maxW = 27;
	drawAuto = true;
	internalBenchmark = false;

	#if defined(USE_OFX_HISTORYPLOT)
	plotHeight = 60;
	numAllocatdPlots = 0;
	plotBaseY = 0;
	plotResolution = 1;
	maxPlotSamples = 4096;
	numActivePlots = 0;
	allPlotsTogether = true;
	#endif

	mainThreadID = getThreadID();

	bgColor = ofColor(0);
	hilightColor = ofColor(44,77,255) * 1.5;
	glColor = ofColor(255,148,79); //Gl logo color
	disabledTextColor = ofColor(255,0,128);
	measuringColor = ofColor(0,130,0);
	frozenColor = hilightColor * 1.5;

	dimColorA = 40;

	freeze = false;

	idleTimeColorFadePercent = 0.5;
	idleTimeColorDecay = 0.97;
	deadThreadExtendedLifeDecSpeed = 0.975;

	longestLabel = 0;
	selection = TIME_MEASUREMENTS_UPDATE_KEY;
	drawLocation = TIME_MEASUREMENTS_BOTTOM_RIGHT;
	numVisible = 0;

	enableKey = TIME_MEASUREMENTS_GLOBAL_TOGGLE_KEY;
	activateKey = TIME_MEASUREMENTS_INTERACT_KEY;
	toggleSampleKey = TIME_MEASUREMENTS_TOGGLE_SAMPLE_KEY;

	menuActive = false;
	drawLines.reserve(50);

	int numHues = 7;
	float brightness = 190.0f;
	for (int i = 0; i < numHues; i++) {
		float hue = fmod( i * (255.0f / float(numHues)), 255.0f);
		ofColor c = ofColor::fromHsb(hue, 255.0f, brightness, 255.0f);
		threadColorTable.push_back(c);
	}

	numThreads = 0;
	configsDir = "configs";
	removeExpiredThreads = true;
	removeExpiredTimings = false;
	settingsLoaded = false;
	drawPercentageAsGraph = true;

	charW = 8; //ofBitmap font char w
	charH = TIME_MEASUREMENTS_LINE_HEIGHT;

	//used for internal benchmark ('B')
	wastedTimeThisFrame = wastedTimeAvg = 0;
	wastedTimeDrawingThisFrame = wastedTimeDrawingAvg = 0;

	addEventHooks();

	//
	startMeasurement(TIME_MEASUREMENTS_UPDATE_KEY, false, false, true);
	stopMeasuring(TIME_MEASUREMENTS_UPDATE_KEY, false);
}

void ofxTimeMeasurements::addEventHooks(ofCoreEvents* eventHooks /*= nullptr*/) {

	if ( eventHooks == nullptr ){
		eventHooks = &ofEvents();
	}else{
    	removeEventHooks(&ofEvents());
	}

	#if (OF_VERSION_MINOR >= 8)

		//-100 and +100 are to make sure we are always the first AND last at update and draw events, so we can sum everyone's times
		#if (OF_VERSION_MINOR < 9)
			ofAddListener(eventHooks->setup, this, &ofxTimeMeasurements::_beforeSetup, OF_EVENT_ORDER_BEFORE_APP - 100);
			ofAddListener(eventHooks->setup, this, &ofxTimeMeasurements::_afterSetup, OF_EVENT_ORDER_AFTER_APP + 100);
		#endif
		ofAddListener(eventHooks->update, this, &ofxTimeMeasurements::_beforeUpdate, OF_EVENT_ORDER_BEFORE_APP - 100);
		ofAddListener(eventHooks->update, this, &ofxTimeMeasurements::_afterUpdate, OF_EVENT_ORDER_AFTER_APP + 100);
		ofAddListener(eventHooks->draw, this, &ofxTimeMeasurements::_beforeDraw, OF_EVENT_ORDER_BEFORE_APP - 100);
		ofAddListener(eventHooks->draw, this, &ofxTimeMeasurements::_afterDraw, OF_EVENT_ORDER_AFTER_APP + 100);
		ofAddListener(eventHooks->keyPressed, this, &ofxTimeMeasurements::_beforeKeyPressed, OF_EVENT_ORDER_BEFORE_APP - 100);
		ofAddListener(eventHooks->keyPressed, this, &ofxTimeMeasurements::_afterKeyPressed, OF_EVENT_ORDER_AFTER_APP + 100);
//		ofAddListener(eventHooks->keyReleased, this, &ofxTimeMeasurements::_beforeKeyReleased, OF_EVENT_ORDER_BEFORE_APP - 100);
//		ofAddListener(eventHooks->keyReleased, this, &ofxTimeMeasurements::_afterKeyReleased, OF_EVENT_ORDER_AFTER_APP + 100);
		ofAddListener(eventHooks->keyPressed, this, &ofxTimeMeasurements::_keyPressed, OF_EVENT_ORDER_BEFORE_APP);
		ofAddListener(eventHooks->exit, this, &ofxTimeMeasurements::_appExited); //to save to xml
		#if defined(USE_OFX_HISTORYPLOT)
			ofAddListener(eventHooks->windowResized, this, &ofxTimeMeasurements::_windowResized); //to save to xml
		#endif
	#else
		#if (OF_VERSION == 7 && OF_VERSION_MINOR >= 2 )
			ofAddListener(eventHooks->update, this, &ofxTimeMeasurements::_beforeUpdate);
			ofAddListener(eventHooks->update, this, &ofxTimeMeasurements::_afterUpdate);
			ofAddListener(eventHooks->draw, this, &ofxTimeMeasurements::_afterDraw);
			ofAddListener(eventHooks->draw, this, &ofxTimeMeasurements::_beforeDraw);
		#else
			ofAddListener(eventHooks->update, this, &ofxTimeMeasurements::_afterUpdate);
			ofAddListener(eventHooks->update, this, &ofxTimeMeasurements::_beforeUpdate);
			ofAddListener(eventHooks->draw, this, &ofxTimeMeasurements::_afterDraw);
			ofAddListener(eventHooks->draw, this, &ofxTimeMeasurements::_beforeDraw);
		#endif
	#endif
}

void ofxTimeMeasurements::addSetupHooks(ofCoreEvents* eventHooks /*= nullptr*/){

	if ( eventHooks == nullptr ){
    	eventHooks = &ofEvents();
	}else{
    	removeSetupHooks(&ofEvents());
	}

	#if (OF_VERSION_MINOR >= 9)
  	ofAddListener(eventHooks->setup, this, &ofxTimeMeasurements::_beforeSetup, OF_EVENT_ORDER_BEFORE_APP - 100);
  	ofAddListener(eventHooks->setup, this, &ofxTimeMeasurements::_afterSetup, OF_EVENT_ORDER_AFTER_APP + 100);
	#endif
}

void ofxTimeMeasurements::removeEventHooks(ofCoreEvents* eventHooks) {

	#if (OF_VERSION_MINOR >= 8)
		//-100 and +100 are to make sure we are always the first AND last at update and draw events, so we can sum everyone's times
		#if (OF_VERSION_MINOR < 9)
		ofRemoveListener(eventHooks->setup, this, &ofxTimeMeasurements::_beforeSetup, OF_EVENT_ORDER_BEFORE_APP - 100);
		ofRemoveListener(eventHooks->setup, this, &ofxTimeMeasurements::_afterSetup, OF_EVENT_ORDER_AFTER_APP + 100);
		#endif

		ofRemoveListener(eventHooks->update, this, &ofxTimeMeasurements::_beforeUpdate, OF_EVENT_ORDER_BEFORE_APP - 100);
		ofRemoveListener(eventHooks->update, this, &ofxTimeMeasurements::_afterUpdate, OF_EVENT_ORDER_AFTER_APP + 100);
		ofRemoveListener(eventHooks->draw, this, &ofxTimeMeasurements::_beforeDraw, OF_EVENT_ORDER_BEFORE_APP - 100);
		ofRemoveListener(eventHooks->draw, this, &ofxTimeMeasurements::_afterDraw, OF_EVENT_ORDER_AFTER_APP + 100);
		ofRemoveListener(eventHooks->keyPressed, this, &ofxTimeMeasurements::_beforeKeyPressed, OF_EVENT_ORDER_BEFORE_APP - 100);
		ofRemoveListener(eventHooks->keyPressed, this, &ofxTimeMeasurements::_afterKeyPressed, OF_EVENT_ORDER_AFTER_APP + 100);
		//ofRemoveListener(eventHooks->.keyReleased, this, &ofxTimeMeasurements::_beforeKeyReleased, OF_EVENT_ORDER_BEFORE_APP - 100);
		//ofRemoveListener(eventHooks->.keyReleased, this, &ofxTimeMeasurements::_afterKeyReleased, OF_EVENT_ORDER_AFTER_APP + 100);
		ofRemoveListener(eventHooks->keyPressed, this, &ofxTimeMeasurements::_keyPressed, OF_EVENT_ORDER_BEFORE_APP - 200);
		ofRemoveListener(eventHooks->exit, this, &ofxTimeMeasurements::_appExited); //to save to xml

		#if defined(USE_OFX_HISTORYPLOT)
  		ofRemoveListener(eventHooks->windowResized, this, &ofxTimeMeasurements::_windowResized); //to save to xml
		#endif
	#else
		#if (OF_VERSION == 7 && OF_VERSION_MINOR >= 2 )
  		ofRemoveListener(eventHooks->update, this, &ofxTimeMeasurements::_beforeUpdate);
  		ofRemoveListener(eventHooks->update, this, &ofxTimeMeasurements::_afterUpdate);
  		ofRemoveListener(eventHooks->draw, this, &ofxTimeMeasurements::_afterDraw);
  		ofRemoveListener(eventHooks->draw, this, &ofxTimeMeasurements::_beforeDraw);
		#else
		ofRemoveListener(eventHooks->update, this, &ofxTimeMeasurements::_afterUpdate);
		ofRemoveListener(eventHooks->update, this, &ofxTimeMeasurements::_beforeUpdate);
		ofRemoveListener(eventHooks->draw, this, &ofxTimeMeasurements::_afterDraw);
		ofRemoveListener(eventHooks->draw, this, &ofxTimeMeasurements::_beforeDraw);
		#endif
	#endif
}


void ofxTimeMeasurements::removeSetupHooks(ofCoreEvents* eventHooks) {
  ofRemoveListener(eventHooks->setup, this, &ofxTimeMeasurements::_beforeSetup, OF_EVENT_ORDER_BEFORE_APP - 100);
  ofRemoveListener(eventHooks->setup, this, &ofxTimeMeasurements::_afterSetup, OF_EVENT_ORDER_AFTER_APP + 100);
}


void ofxTimeMeasurements::_windowResized(ofResizeEventArgs &e) {
	#if defined(USE_OFX_HISTORYPLOT)
	int hist = plotResolution * e.width;
	map<string, ofxHistoryPlot*>::iterator it = plots.begin();
	while(it != plots.end()){
		if(it->second != NULL){
			it->second->setMaxHistory(MIN(maxPlotSamples, hist));
		}
		++it;
	}
	#endif
}


void ofxTimeMeasurements::setThreadColors(const vector<ofColor> & tc){
	threadColorTable.clear();
	threadColorTable = tc;
}


ofxTimeMeasurements* ofxTimeMeasurements::instance(){
	if (!singleton){   // Only allow one instance of class to be generated.
		singleton = new ofxTimeMeasurements();
	}
	return singleton;
}

void ofxTimeMeasurements::setup(){}

void ofxTimeMeasurements::setConfigsDir(string d){
	configsDir = d;
	loadSettings(); //as we load settings on construction time, lets try re-load settings
					//a second time when a new configs location is given
}


void ofxTimeMeasurements::setDeadThreadTimeDecay(float decay){
	deadThreadExtendedLifeDecSpeed = ofClamp(decay, idleTimeColorDecay, 1.0);
}

float ofxTimeMeasurements::getHeight() const{
	if (!enabled) return 0;
	return  (drawLines.size() + 1 ) * charH;
}

float ofxTimeMeasurements::getPlotsHeight(){
	#if defined(USE_OFX_HISTORYPLOT)
	if(allPlotsTogether){
		if(numActivePlots >  0) return plotHeight + numActivePlots * charH; // for text labelsH
		else return 0;
	}else{
		return numActivePlots * plotHeight;
	}
	#endif
	return 0.0f;
}


float ofxTimeMeasurements::getLastDurationFor(const string & ID){

	float r = 0.0f;
	unordered_map<string,TimeMeasurement*>::iterator it;
	it = times.find(ID);
	if ( it != times.end() ){	//not found!
		r = it->second->duration / nanosecondsPerMillisecond;
	}
	return r;
}


float ofxTimeMeasurements::getAvgDurationFor(const string & ID){

	float r = 0.0f;
	unordered_map<string,TimeMeasurement*>::iterator it;
	it = times.find(ID);
	if ( it != times.end() ){	//not found!
		r = it->second->avgDuration / nanosecondsPerMillisecond;
	}
	return r;
}

void ofxTimeMeasurements::setHighlightColor(ofColor c){
	hilightColor = c;
	threadInfo[mainThreadID].color = c;
}

#ifndef TARGET_OPENGLES
bool ofxTimeMeasurements::startMeasuringGL(const string & name){

	if (!enabled) return true;

	string glName = glPrefix + name;
	GL_Measurement * m;
	auto it = glTimes.find(glName);
	if (it == glTimes.end()){
		m = new GL_Measurement();
		m->init();
		glTimes[glName] = m;
		glMeasurementMode = true;
		TS_START_NIF(glName);
		TS_STOP_NIF(glName);
		glMeasurementMode = false;
	}else{
		m = it->second;
	}
	TimeMeasurement * tm = times[glName];
	bool started = false;
	bool nested = !measuringGlStack.empty();
	if (nested && !m->supportsNesting()){
		ofLogError("ofxTimeMeasurements") << "Can't startMeasuringGL()! You can't have nested GL measurements : " << name;
	}else if (tm->settings.enabled && m->canStartMeasuring()){
		m->start();
		started = true;
	}
	measuringGlStack.emplace_back(glName, started);
	return tm->settings.enabled;
}

void ofxTimeMeasurements::stopMeasuringGL(const string & name){

	if (!enabled) return;

	string glName = glPrefix + name;
	if (measuringGlStack.empty() || measuringGlStack.back().first != glName){
		ofLogError("ofxTimeMeasurements") << "Can't stopMeasuringGL()! Measurements must stop in reverse start order : " << name;
		return;
	}
	bool started = measuringGlStack.back().second;
	measuringGlStack.pop_back();
	if (started){
		glTimes.at(glName)->stop();
	}
	if (measuringGlStack.empty()){
		TimeMeasurement* tm = times.at(glName);
		if (tm->settings.enabled){
			// A scope can run while its previous GPU query is still pending.
			tm->ranTopLevelGL = true;
		}
	}
}
#endif


bool ofxTimeMeasurements::startMeasuring(const string & ID, bool accumulate, bool ifClause){
	return startMeasurement(ID, accumulate, ifClause, false);
}


bool ofxTimeMeasurements::startMeasurement(const string & ID, bool accumulate, bool ifClause, bool eventScope){
	if(!enabled) return true;

	uint64_t wastedTime;
	if(internalBenchmark){
		wastedTime = nowNanoseconds();
	}

	if(!settingsLoaded){
		loadSettings();
		settingsLoaded = true;
	}

	ThreadId thread = getThreadID();
	#ifndef TARGET_OPENGLES
	if(glMeasurementMode){
		thread = ThreadId();
	}
	#endif

	ofScopedLock lock(mutex);
	auto threadIt = threadInfo.find(thread);
	if(threadIt == threadInfo.end()){
		threadIt = threadInfo.emplace(thread, ThreadInfo{}).first;
		auto & info = threadIt->second;
		if(isMainThread(thread)){
			info.color = hilightColor;
			info.order = 0;
			info.tree.setup("Main Thread");
		}else{
			info.color = threadColorTable.empty() ? hilightColor : threadColorTable[numThreads % threadColorTable.size()];
			info.order = ++numThreads;
			#ifndef TARGET_OPENGLES
			if(thread == ThreadId()){
				threadIDGL = info.order;
				info.color = glColor;
				info.tree.setup("OpenGL");
			}else
			#endif
			{
				string threadName = "Thread";
				#ifndef TARGET_WIN32
				char name[64];
				if(pthread_getname_np(pthread_self(), name, sizeof(name)) == 0){
					threadName = name;
				}
				#endif
				info.keyPrefix = "T" + ofToString(info.order) + ":";
				info.tree.setup(info.keyPrefix + " " + threadName);
			}
		}
	}
	auto & info = threadIt->second;
	auto entry = info.timings.find(ID);
	if(entry == info.timings.end()){
		// Redraws can run inside another callback. Keep automatic rows independent of the call stack.
		const bool rootScope = eventScope || info.activeTimings.empty();
		const string key = info.keyPrefix + ID;
		auto stored = times.find(key);
		TimeMeasurement * measurement;
		if(stored == times.end()){
			measurement = new TimeMeasurement();
			measurement->key = key;
			auto saved = settings.find(key);
			if(saved != settings.end()){
				measurement->settings = saved->second;
				if(rootScope){
					measurement->settings.visible = true;
				}
			}
			times.emplace(key, measurement);
		}else{
			measurement = stored->second;
		}
		auto * parent = rootScope ? info.tree.getRoot() : info.activeTimings.back().entry->second.node;
		auto * node = eventScope && ID == TIME_MEASUREMENTS_SETUP_KEY
			? parent->prependChild(key) : parent->addChildren(key);
		entry = info.timings.emplace(ID, ThreadInfo::Timing{measurement, node}).first;
	}

	auto * t = entry->second.measurement;
	const bool sectionEnabled = t->settings.enabled;
	const bool topLevel = info.activeTimings.empty();
	const bool started = !t->measuring;
	// Map entries keep their addresses when inserting new timing names.
	info.activeTimings.push_back({&*entry, started});
	if(!started){
		lock.unlock();
		ofLogWarning("ofxTimeMeasurements") << "Timer \"" << t->key
			<< "\" is already active. Use a distinct name for a nested scope.";
		return sectionEnabled;
	}

	t->life = 1.0f;
	t->measuring = true;
	t->canceledByDisable = false;
	t->ifClause = ifClause;
	t->accumulating = accumulate;
	t->error = false;
	t->updatedLastFrame = true;
	const uint64_t startTime = nowNanoseconds();
	t->nanosecondsStart = startTime;
	t->thread = thread;
	if(topLevel && sectionEnabled && thread != ThreadId() && !isMainThread(thread)){
		info.workerTiming = t;
	}

	lock.unlock();
	if(internalBenchmark){
		wastedTimeThisFrame += startTime - wastedTime;
	}
	return sectionEnabled;
}


float ofxTimeMeasurements::stopMeasuring(const string & ID, bool accumulate){
	return stopMeasurement(ID, accumulate, false);
}


float ofxTimeMeasurements::stopMeasurement(const string & ID, bool accumulate, bool eventBoundary){
	if(!enabled) return 0.0f;
	const uint64_t timeNow = nowNanoseconds(); // Sample before waiting for the lock.

	ThreadId thread = getThreadID();
	#ifndef TARGET_OPENGLES
	if(glMeasurementMode){
		thread = ThreadId();
	}
	#endif

	ofScopedLock lock(mutex);
	auto threadIt = threadInfo.find(thread);
	if(threadIt == threadInfo.end()) return 0.0f;

	auto & info = threadIt->second;
	auto & stack = info.activeTimings;
	if(eventBoundary && !stack.empty() && stack.back().entry->first != ID){
		const auto event = std::find_if(stack.rbegin(), stack.rend(), [&](const ThreadInfo::ActiveTiming & active){
			return active.entry->first == ID;
		});
		if(event != stack.rend()){
			// A no-if timer can continue after its automatic event scope ends.
			for(auto it = event.base(); it != stack.end(); ++it){
				if(!it->started) continue;
				auto * open = it->entry->second.measurement;
				if(!open->ifClause){
					open->detachedFromEvent = true;
				}else{
					open->measuring = false;
					if(!open->error){
						ofLogWarning("ofxTimeMeasurements") << "Timer \"" << open->key
							<< "\" was left open at the end of " << ID << ". End the timer before returning from the event.";
					}
					open->error = true;
				}
			}
			stack.erase(event.base(), stack.end());
		}
	}

	TimeMeasurement * t;
	if(!stack.empty() && stack.back().entry->first == ID){
		const auto active = stack.back();
		stack.pop_back();
		if(!active.started) return 0.0f;
		t = active.entry->second.measurement;
	}else{
		auto requested = info.timings.find(ID);
		t = requested == info.timings.end() ? nullptr : requested->second.measurement;
		if(eventBoundary || !t || !t->detachedFromEvent){
			if(t && t->canceledByDisable){
				t->canceledByDisable = false;
				return 0.0f;
			}
			if(t && !t->measuring){
				t->error = true;
			}
			const string activeName = stack.empty() ? "(none)" : stack.back().entry->second.measurement->key;
			const string requestedName = info.keyPrefix + ID;
			lock.unlock();
			ofLogWarning("ofxTimeMeasurements") << "Can't stop timer \"" << requestedName
				<< "\". Active timer: " << activeName;
			return 0.0f;
		}
	}

	t->measuring = false;
	t->detachedFromEvent = false;
	t->error = false;
	t->updatedLastFrame = true;
	const uint64_t duration = timeNow - t->nanosecondsStart;
	t->duration = duration;
	if(info.workerTiming == t){
		const uint64_t start = std::max(t->nanosecondsStart, previousFrameTime);
		if(timeNow > start){
			info.workerNanosecondsThisFrame += timeNow - start;
		}
		info.workerTiming = nullptr;
	}
	if(!freeze){
		if(averaging){
			t->avgDuration += (duration - t->avgDuration) * timeAveragePercent;
		}else{
			t->avgDuration = duration;
		}
		if(accumulate){
			t->accumulatedNanoseconds += duration;
			++t->numAccumulations;
		}
	}

	lock.unlock();
	if(internalBenchmark){
		wastedTimeThisFrame += nowNanoseconds() - timeNow;
	}
	return duration / nanosecondsPerMillisecond;
}


void ofxTimeMeasurements::setDrawLocation(ofxTMDrawLocation l, ofVec2f p){
	drawLocation = l;
	customDrawLocation = p;
}


void ofxTimeMeasurements::_afterDraw(ofEventArgs &d){
	stopMeasurement(TIME_MEASUREMENTS_DRAW_KEY, false, true);
	if(drawAuto){
		autoDraw();
	}
};


void ofxTimeMeasurements::autoDraw(){

	float yy = 0;
	#ifdef USE_OFX_HISTORYPLOT
	yy = getPlotsHeight();
	#endif

	switch(drawLocation){

		case TIME_MEASUREMENTS_TOP_LEFT:
			draw(TIME_MEASUREMENTS_EDGE_GAP_H,TIME_MEASUREMENTS_EDGE_GAP_V);
			break;
		case TIME_MEASUREMENTS_TOP_RIGHT:
			draw( ofGetWidth() / uiScale - getWidth() - TIME_MEASUREMENTS_EDGE_GAP_H,
				 TIME_MEASUREMENTS_EDGE_GAP_V);
			break;
		case TIME_MEASUREMENTS_BOTTOM_LEFT:
			draw(TIME_MEASUREMENTS_EDGE_GAP_H,
				 ofGetHeight() / uiScale - getHeight() - TIME_MEASUREMENTS_EDGE_GAP_V - yy);
			break;
		case TIME_MEASUREMENTS_BOTTOM_RIGHT:
			draw( ofGetWidth() / uiScale - getWidth() - TIME_MEASUREMENTS_EDGE_GAP_H,
				 ofGetHeight() / uiScale - getHeight() - TIME_MEASUREMENTS_EDGE_GAP_V - yy);
			break;
		case TIME_MEASUREMENTS_CUSTOM_LOCATION:
			draw(customDrawLocation.x, customDrawLocation.y);
			break;
		default:
			draw(TIME_MEASUREMENTS_EDGE_GAP_H,TIME_MEASUREMENTS_EDGE_GAP_V);
			ofLogError("ofxTimeMeasurements") << "Unknown Draw Location!";
			break;
	}
}


void ofxTimeMeasurements::updateLongestLabel(){

	longestLabel = 0;
	for(size_t i = 0; i < drawLines.size(); i++ ){

		TimeMeasurement *t = drawLines[i].tm;
		if (t){
			if (t->settings.visible){ //kinda redundant ...
				int len = drawLines[i].formattedKey.length();
				if (len > longestLabel){
					longestLabel = len;
				}
			}
		}
	}
}

#ifndef TARGET_OPENGLES
void ofxTimeMeasurements::updateGLMeasurements(){
	for(auto & it : glTimes){
		it.second->update();
		TimeMeasurement * tm = times[it.first];
		if (it.second->isMeasurementReady()){
			it.second->acknowledgeMeasurement();
			tm->duration = it.second->getMeasurementNanoseconds();
			if (!freeze) {
				if(!averaging){
					tm->avgDuration = tm->duration;
				}else{
					tm->avgDuration = (1.0f - timeAveragePercent) * tm->avgDuration + tm->duration * timeAveragePercent;
				}
			}
			tm->isGL = true;
			tm->life = 1.0;
		}
		tm->ifClause = true;
		tm->updatedLastFrame = true;
	}
}
#endif

void ofxTimeMeasurements::draw(int x, int y) {

	if (!enabled){
		return;
	}

	float fr = ofGetFrameRate();
	uint64_t timeNow;
	if(internalBenchmark){
		timeNow = nowNanoseconds();
	}
	currentFrameNum = ofGetFrameNum();
	if(currentFrameNum%120 == 60){
		int newFrameRate = ofGetTargetFrameRate();
		if(newFrameRate > 0.0f){
			#if defined(USE_OFX_HISTORYPLOT)
			if(newFrameRate != desiredFrameRate){
				for(auto p : plots){
					if(p.second){
						p.second->clearHorizontalGuides();
						p.second->addHorizontalGuide(1000.0f/newFrameRate, ofColor(0,255,0, 128));
					}
				}
			}
			#endif
			desiredFrameRate = newFrameRate;
		}
	}

	#ifndef TARGET_OPENGLES
	updateGLMeasurements();
	#endif

	drawLines.clear();
	constexpr int selectionBlinkHz = 15;
	using BlinkHalfPeriods = std::chrono::duration<int64_t, std::ratio<1, 2 * selectionBlinkHz>>;
	const bool selectionBlinkOn = menuActive && (std::chrono::duration_cast<BlinkHalfPeriods>(
		std::chrono::steady_clock::now().time_since_epoch()).count() % 2 == 0);
	const double percentPerNanosecond = desiredFrameRate / (10 * nanosecondsPerMillisecond);
	#ifndef TARGET_OPENGLES
	bool hasGLTimings = false;
	double activeGLDuration = 0.0;
	#endif

	mutex.lock();
	const uint64_t frameTime = nowNanoseconds();

	vector<TimeMeasurement*> toResetUpdatedLastFrameFlag;

	//update time stuff, build draw lists
	for( unordered_map<string,TimeMeasurement*>::iterator ii = times.begin(); ii != times.end(); ++ii ){
		TimeMeasurement* t = ii->second;
		string key = ii->first;
		#ifndef TARGET_OPENGLES
		if (t->isGL){
			hasGLTimings = true;
			if (t->settings.enabled && t->ranTopLevelGL){
				activeGLDuration += t->avgDuration;
			}
		}
		t->ranTopLevelGL = false;
		#endif
		if(!t->measuring){
			if (t->life > 0.01f){
				t->life *= idleTimeColorDecay; //decrease life
			}else{ //life decays very slow when very low
				t->life *= deadThreadExtendedLifeDecSpeed; //decrease life very slowly
			}
		}
		toResetUpdatedLastFrameFlag.push_back(t);
	}

	#ifndef TARGET_OPENGLES
	if (!freeze){
		glFrameDuration = activeGLDuration;
	}
	#endif

	unordered_map<ThreadId, ThreadInfo>::iterator ii;
	vector<ThreadId> expiredThreads;

	//lets make sure the Main Thread is always on top
	vector< ThreadContainer > sortedThreadList;

	for( ii = threadInfo.begin(); ii != threadInfo.end(); ++ii ){ //walk all thread trees
		ThreadContainer cont;
		cont.id = ii->first;
		cont.info = &ii->second;
		if (isMainThread(ii->first)){ //is main thread
			sortedThreadList.insert(sortedThreadList.begin(), cont);
		}else{
			sortedThreadList.push_back(cont);
		}
	}
	std::sort(sortedThreadList.begin(), sortedThreadList.end(), compareThreadPairs);

	#if defined(USE_OFX_HISTORYPLOT)
	vector<ofxHistoryPlot*> plotsToDraw;
	#endif

	for(size_t k = 0; k < sortedThreadList.size(); k++ ){ //walk all thread trees

		ThreadId thread = sortedThreadList[k].id;
		MinimalTree &tree = sortedThreadList[k].info->tree;

		ThreadInfo & tinfo = threadInfo[thread];
		const bool mainThread = isMainThread(thread);
		double mainDuration = 0.0;
		PrintedLine header;
		header.formattedKey = "+ " + tree.getRoot()->getData();
		header.color = tinfo.color;
		header.lineBgColor = ofColor(header.color, dimColorA * 2); //header twice as alpha
		header.key = tree.getRoot()->getData(); //key for selection, is thread name
		#ifndef TARGET_OPENGLES
		if (tinfo.order == threadIDGL && hasGLTimings){
			header.time = ofToString(glFrameDuration * percentPerNanosecond, 1) + "%";
		}
		#endif
		const size_t headerIndex = drawLines.size();
		drawLines.push_back(header); //add header to drawLines

		int numAlive = 0;
		int numAdded = 0;

		#if defined(USE_OFX_HISTORYPLOT)
		float winW = ofGetWidth();
		#endif

		std::vector<std::pair<MinimalTree::Node*, int>> allKeys;
		tree.getRoot()->getAllData(allKeys);

		for(auto & pair : allKeys){

			MinimalTree::Node * node = pair.first;

			if(node->getParent()){ //skip root
				std::string key = node->getData();
				int level = pair.second;

				TimeMeasurement * t = times[key];
				if(t->thread == thread){
					if(t->numAccumulations > 0 && !freeze){
						// Smooth the completed frame total once, after adding up its raw samples.
						if(averaging && t->displayedAccumulations > 0){
							t->displayedAccumulatedNanoseconds +=
								(t->accumulatedNanoseconds - t->displayedAccumulatedNanoseconds) * timeAveragePercent;
						}else{
							t->displayedAccumulatedNanoseconds = t->accumulatedNanoseconds;
						}
						t->displayedAccumulations = t->numAccumulations;
					}

					#if defined(USE_OFX_HISTORYPLOT)
					bool plotActive = false;
					ofxHistoryPlot* plot = plots[key];
					if(plot){
						if(t->settings.plotting){
							if(t->updatedLastFrame && (!t->accumulating || t->numAccumulations > 0)){
								//update plot res every now and then
								if(currentFrameNum%120 == 1) plot->setMaxHistory(MIN(maxPlotSamples, winW * plotResolution));
								if (!freeze && t->settings.enabled) {
									if (t->accumulating) {
										plot->update(t->displayedAccumulatedNanoseconds / nanosecondsPerMillisecond);
									}
									else {
										plot->update(t->avgDuration / nanosecondsPerMillisecond);
									}
								}
							}
							plotsToDraw.push_back(plot);
							plotActive = true;
						}
					}
					#endif

					bool visible = t->settings.visible;
					bool alive = t->life > 0.0001;
					if(alive){
						numAlive++;
					}

					if (visible && (removeExpiredTimings ? alive : true)){
						PrintedLine l;
						l.key = key;
						l.tm = t;
						l.lineBgColor = ofColor(tinfo.color, dimColorA);

						int depth = level;
						for(int i = 0; i < depth; ++i) l.formattedKey += " ";

						if (node->getNumChildren() == 0){
							l.formattedKey += "-";
						}else{
							l.formattedKey += "+";
						}
						string keyStr;
						if (!t->isGL){
							keyStr = key;
						}else{ //lets remove the GL_ prefiix on display
							#ifndef TARGET_OPENGLES
							keyStr = key.substr(glPrefix.size(), key.size() - glPrefix.size());
							#endif
						}
						l.formattedKey += keyStr + string(t->accumulating ? "[" + ofToString(t->displayedAccumulations)+ "]" : "" );
						const bool showCantDisable = menuActive && !cantDisableSelection.empty() && key == cantDisableSelection;
						l.isAccum = t->accumulating;
						l.time = showCantDisable ? cantDisableLabel : getTimeStringForTM(t);
						if(drawPercentageAsGraph && !showCantDisable){
							l.percentGraph = getPctForTM(t);
						}

						l.color = tinfo.color * ((1.0 - idleTimeColorFadePercent) + idleTimeColorFadePercent * t->life);
						if(showCantDisable){
							l.color = disabledTextColor.getInverted();
						}else if (!t->settings.enabled){
							if(t->ifClause){
								l.color = disabledTextColor;
							}else{
								l.color = disabledTextColor.getInverted();
							}
						}

						#if defined(USE_OFX_HISTORYPLOT)
						if(plotActive){
							l.plotColor = ofColor(plots[key]->getColor(), 200);
						}
						#endif

						if (selectionBlinkOn && t->key == selection){
							l.color.invert();
							l.lineBgColor = ofColor(tinfo.color, dimColorA * 1.5);
						}

						drawLines.push_back(l);
						numAdded++;
					}

					if(mainThread && (key == TIME_MEASUREMENTS_DRAW_KEY || key == TIME_MEASUREMENTS_UPDATE_KEY)){
						mainDuration += t->avgDuration;
					}
					//reset accumulator
					t->numAccumulations = 0;
					t->accumulatedNanoseconds = 0;
				}
			}
		}

		if(mainThread){
			drawLines[headerIndex].time = ofToString(mainDuration * percentPerNanosecond, 1) + "%";
		}else if(thread != ThreadId()){
			uint64_t workerNanoseconds = tinfo.workerNanosecondsThisFrame;
			if(tinfo.workerTiming){
				// Split an open scope at the frame boundary so its time is counted once.
				const uint64_t start = std::max(tinfo.workerTiming->nanosecondsStart, previousFrameTime);
				if(frameTime > start){
					workerNanoseconds += frameTime - start;
				}
			}
			tinfo.workerNanosecondsThisFrame = 0;
			if(!freeze){
				if(averaging){
					tinfo.workerFrameDuration += (workerNanoseconds - tinfo.workerFrameDuration) * timeAveragePercent;
				}else{
					tinfo.workerFrameDuration = workerNanoseconds;
				}
			}
			drawLines[headerIndex].time = ofToString(tinfo.workerFrameDuration * percentPerNanosecond, 1) + "%";
		}

		#if defined(USE_OFX_HISTORYPLOT)
		numActivePlots = (int)plotsToDraw.size();
		#endif

		if (numAlive == 0 && removeExpiredThreads){
			//drop that whole section if all entries in it are not alive
			for(int i = 0; i < numAdded + 1; i++){
				if(drawLines.size() > 0){
					int delID = (int)drawLines.size() - 1;
					//clear selection if needed
					if (selection == drawLines[delID].key){
						selection = TIME_MEASUREMENTS_UPDATE_KEY;
					}
					drawLines.erase(drawLines.begin() + delID);
				}
			}
			expiredThreads.push_back(thread);
		}
	}

	//delete expired threads
	for(size_t i = 0; i < expiredThreads.size(); i++){
		unordered_map<ThreadId, ThreadInfo>::iterator treeIt = threadInfo.find(expiredThreads[i]);
		if (treeIt != threadInfo.end()) threadInfo.erase(treeIt);
	}

	previousFrameTime = frameTime;
	mutex.unlock();

	updateLongestLabel();

	//find headers
	int tempMaxW = -1;
	const int rightPadding = 1;
	vector<size_t> headerLocations;
	for(size_t i = 0; i < drawLines.size(); i++ ){
		if (drawLines[i].tm){ //its a measurement
			//add padding to draw in columns
			for(int j = (int)drawLines[i].formattedKey.length(); j < longestLabel; j++){
				drawLines[i].formattedKey += " ";
			}
			if (!drawLines[i].tm->error){
				drawLines[i].shouldDrawPctGraph = true;
				drawLines[i].fullLine = drawLines[i].formattedKey + " " + drawLines[i].time;
			}else{
				drawLines[i].shouldDrawPctGraph = false;
				drawLines[i].fullLine = drawLines[i].formattedKey + "    Error!" ;
			}
			int len = (int)drawLines[i].fullLine.length();
			if(len > tempMaxW) tempMaxW = len;
			if(drawLines[i].tm->measuring) drawLines[i].shouldDrawPctGraph = false;
		}else{ //its a header
			drawLines[i].fullLine = drawLines[i].formattedKey;
			drawLines[i].shouldDrawPctGraph = false;
			headerLocations.push_back(i);
		}
	}
	for(size_t i : headerLocations){
		auto & header = drawLines[i];
		if(header.time.empty()) continue;
		const int valueColumn = tempMaxW - static_cast<int>(header.time.size()) - rightPadding;
		const int labelColumns = valueColumn - 2;
		if(labelColumns < 3) continue;
		int labelLength = static_cast<int>(ofUTF8Length(header.fullLine));
		if(labelLength > labelColumns){
			header.fullLine = ofUTF8Substring(header.fullLine, 0, labelColumns - 3) + "...";
			labelLength = labelColumns;
		}
		header.fullLine.append(valueColumn - labelLength, ' ');
		header.fullLine += header.time;
	}

	if(freeze){
		PrintedLine status;
		status.fullLine = " Frozen! 'F'";
		status.color = currentFrameNum%5 < 4 ? frozenColor : ofColor::white;
		status.lineBgColor = ofColor(hilightColor, dimColorA);
		status.shouldDrawPctGraph = false;
		drawLines.push_back(status);
	}

	int numInstructionLines = 0;
	if(menuActive){ //add instructions line if menu active
		PrintedLine l;
		//title line
		l.color = hilightColor;
		l.lineBgColor = ofColor(hilightColor, dimColorA * 2);
		l.fullLine = " KEYBOARD COMMANDS "; //len = 23
		int numPad = 2 + ceil((getWidth() - charW * (23)) / charW);
		for(size_t i = 0; i < floor(numPad/2.0); i++ ) l.fullLine = "#" + l.fullLine;
		for(size_t i = 0; i < ceil(numPad/2.0); i++ ) l.fullLine += "#";
		l.fullLine = " " + l.fullLine;
		drawLines.push_back(l); numInstructionLines++;
		//key command lines
		l.lineBgColor = ofColor(hilightColor, dimColorA);
		l.fullLine = " 'UP/DOWN' select measur."; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'LFT/RGHT' expand/collaps"; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'RET' toggle code section"; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'A' average measurements"; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'F' freeze measurements"; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'L' cycle widget location"; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'PG_DWN' en/disable addon"; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'V' expand all measur."; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " '+'/'-' GUI size"; drawLines.push_back(l); numInstructionLines++;
		#if defined USE_OFX_HISTORYPLOT
		l.fullLine = " 'P' plot selectd measur."; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'G' toggle plot grouping"; drawLines.push_back(l); numInstructionLines++;
		l.fullLine = " 'C' clear all plots"; drawLines.push_back(l); numInstructionLines++;
		#endif
	}

	maxW = tempMaxW;

	ofSetupScreen(); //mmmm----
	ofPushStyle();
	ofSetRectMode(OF_RECTMODE_CORNER);
	ofSetDrawBitmapMode(OF_BITMAPMODE_SIMPLE);
	ofEnableAlphaBlending();

	ofPushMatrix();
	ofScale(uiScale,uiScale);

	ofFill();

	//draw all plots
	#if defined(USE_OFX_HISTORYPLOT)
	//int numCols = plotsToDraw.size()

	float highest = FLT_MIN;
	int plotC = 0;
	for(auto plot : plotsToDraw){
		if(allPlotsTogether){ //lets find the range that covers all the plots
			float high = plot->getHighestValue();
			if (high > highest) highest = high;
			plot->setDrawTitle(false);
			if(plotC == 0){
				plot->setDrawBackground(true);
				plot->setDrawGrid(true);
			}else{
				plot->setDrawBackground(false);
				plot->setDrawGrid(false);
			}
			plot->setShowSmoothedCurve(false);
		}else{
			plot->setDrawTitle(true);
			plot->setDrawBackground(true);
			plot->setDrawGrid(true);
			plot->setLowerRange(0);
			plot->setShowSmoothedCurve(false);
			plot->setDrawGrid(true);
		}
		plotC++;
	}

	float canvasW = ofGetWidth() / uiScale;
	float canvasH = ofGetHeight() / uiScale;

	ofSetColor(255);
	if(allPlotsTogether && !plotsToDraw.empty()){
		ofMesh plotBackground;
		plotBackground.setMode(OF_PRIMITIVE_TRIANGLES);
		addColoredQuad(plotBackground, 0, canvasH - plotHeight, canvasW, canvasH, ofColor(0, 230));
		plotBackground.draw();
	}

	for(size_t i = 0; i < plotsToDraw.size(); i++){
		int y = (plotBaseY == 0 ? canvasH : plotBaseY) - plotHeight * (i + 1) ;
		if(allPlotsTogether){
			plotsToDraw[i]->setRange(0, highest);
			y = ((plotBaseY == 0 ? canvasH : plotBaseY) - plotHeight) ;
		}
		plotsToDraw[i]->draw(0, y, canvasW , plotHeight);
		if(!allPlotsTogether){
			ofSetColor(99);
			if(i != plotsToDraw.size() -1){
				ofDrawLine(0, y, canvasW , y );
			}
		}
	}

	beginTextBatch(); /////////////////////////////////////
	for(size_t i = 0; i < plotsToDraw.size(); i++){
		if(allPlotsTogether){
			ofSetColor(plotsToDraw[i]->getColor());
			float val = plotsToDraw[i]->getLatestValue();
			string msg = plotsToDraw[i]->getVariableName() + " " + ofToString(val, 2);
			drawString(msg,
					   canvasW - charW * (msg.size() + 0.75 ),
					   canvasH - plotHeight  - 4 - charH * (plotsToDraw.size() -1 - i)
					   );
		}
	}
	endTextBatch(); /////////////////////////////////////
	#endif

	const float totalW = getWidth();
	const float totalH = getHeight();
	widgetMesh.clear();
	widgetMesh.setMode(OF_PRIMITIVE_TRIANGLES);
	addColoredQuad(widgetMesh, x, y + 1, x + totalW, y + 1 + totalH, bgColor);

	for(size_t i = 0; i < drawLines.size(); i++){
		const PrintedLine & line = drawLines[i];
		const float rowTop = y + i * charH;
		const float rowHeight = charH + (line.tm ? 0 : 1);
		addColoredQuad(widgetMesh, x, rowTop, x + totalW, rowTop + rowHeight, line.lineBgColor);
		if(line.isAccum && line.tm != NULL){
			addColoredQuad(widgetMesh, x + totalW, rowTop + 3, x + totalW - 5, rowTop + charH + 2, ofColor(line.color, 128));
		}
		if(line.plotColor.a > 0){ //plot highlight on the sides
			const float markerY = rowTop + 2.4f + (fontRenderer == RENDER_WITH_OF_BITMAP_FONT ? -2 : 0);
			const auto first = static_cast<ofIndexType>(widgetMesh.getNumVertices());
			widgetMesh.addVertex({float(x), markerY, 0});
			widgetMesh.addVertex({float(x), markerY + charH, 0});
			widgetMesh.addVertex({x + charW * 0.7f, markerY + charH * 0.5f, 0});
			widgetMesh.addColor(line.plotColor);
			widgetMesh.addColor(line.plotColor);
			widgetMesh.addColor(line.plotColor);
			widgetMesh.addTriangle(first, first + 1, first + 2);
		}

		if(drawPercentageAsGraph && line.shouldDrawPctGraph && line.percentGraph > 0.02f){
			const float barLeft = x + totalW - charW * 7;
			const float barTop = rowTop + 0.2f * rowHeight;
			const float pct = MIN(line.percentGraph, 1.0);
			unsigned char a = 64;
			ofColor gC;
			if(line.percentGraph > 1.0){
				gC = ofColor(255,0,0, (currentFrameNum%4 > 2) ? 1.5 * a : a);
			}else{
				gC = ofColor(line.lineBgColor, a) * (1.0f - pct) + ofColor(255,0,0,a) * pct;
			}

			addColoredQuad(widgetMesh, barLeft, barTop, barLeft + charW * 6.25f * pct, barTop + rowHeight * 0.65f, gC);
		}
	}

	// Screen coordinates map to framebuffer pixels before UI scaling.
	const auto snapToPixel = [this](float position){
		return std::round(position * uiScale) / uiScale;
	};
	const float dividerLeft = snapToPixel(x);
	const float dividerRight = snapToPixel(x + totalW);
	const float dividerHeight = std::max(1.0f, std::round(uiScale)) / uiScale;
	const float footerTop = y + totalH - charH;
	const ofColor dividerColor = hilightColor * 0.6f;
	const auto addDivider = [&](float top){
		addColoredQuad(widgetMesh, dividerLeft, top, dividerRight, top + dividerHeight, dividerColor);
	};
	addDivider(snapToPixel(y));
	addDivider(snapToPixel(footerTop));
	addDivider(snapToPixel(y + totalH + 1) - dividerHeight);
	if(menuActive){
		const float menuTop = footerTop - numInstructionLines * charH;
		addDivider(snapToPixel(menuTop));
		addDivider(snapToPixel(menuTop + charH));
	}
	float benchmarkY = y;
	if(internalBenchmark){
		if(drawLocation == TIME_MEASUREMENTS_TOP_LEFT ||
		   drawLocation == TIME_MEASUREMENTS_TOP_RIGHT ||
		   drawLocation == TIME_MEASUREMENTS_CUSTOM_LOCATION ){
			benchmarkY += (drawLines.size() + 2.5) * charH;
		}
		addColoredQuad(widgetMesh, x, benchmarkY - charH, x + totalW, benchmarkY, ofColor::black);
	}
	ofSetColor(255);
	widgetMesh.draw();

	// all text drawn between these begin/end() calls
	beginTextBatch(); ////////////////////////////////////////////////////////////////////

	for(size_t i = 0; i < drawLines.size(); i++){
		ofSetColor(drawLines[i].color);
		drawString(drawLines[i].fullLine, x , y + (i + 1) * charH);
	}

	bool missingFrames = fabs(fr - desiredFrameRate) > desiredFrameRate * 0.025f;
	char msg[128];
	if(missingFrames){
		snprintf(msg, sizeof(msg), "%2.1f fps (%d)", fr, (int)desiredFrameRate);
		ofSetColor(170,33,33); //reddish fps below desired fps
	}else{
		snprintf(msg, sizeof(msg), "%2.1f fps", fr);
		ofSetColor(hilightColor);
	}
	int lastLine = ( drawLines.size() + 1 ) * charH;
	int footerColumn = std::max(0, maxW - (int)strlen(msg) - rightPadding);
	drawString(msg, x + footerColumn * charW, y + lastLine);
	
	//show activate menu key
	if(menuActive ) ofSetColor(hilightColor.getInverted());
	else ofSetColor(hilightColor);
	drawString(" '" + ofToString(char(activateKey)) + "'", x, y + lastLine);

	//show averaging warning
	if (averaging) {
		if (currentFrameNum % 5 < 2) ofSetColor(hilightColor);
		else ofSetColor(ofColor::limeGreen);
		drawString(" avg!", x + charW * 3.5, y + lastLine);
	}

	endTextBatch(); ////////////////////////////////////////////////////////////////////////

	if(internalBenchmark){
		ofSetColor(currentFrameNum%3 ? 255 : 64);
		const FontRenderer oldFontRenderer = fontRenderer;
		if (fontRenderer != RENDER_WITH_OFXSLUG) fontRenderer = RENDER_WITH_OF_BITMAP_FONT;
		drawString(" Meas: " + ofToString(wastedTimeAvg / nanosecondsPerMillisecond, 2) + "ms " +
				   " Draw: " + ofToString(wastedTimeDrawingAvg / nanosecondsPerMillisecond, 2) + "ms ",
				   x, benchmarkY - charH * 0.12);
		endTextBatch();
		fontRenderer = oldFontRenderer;
	}

	for(size_t i = 0; i < toResetUpdatedLastFrameFlag.size(); i++){
		toResetUpdatedLastFrameFlag[i]->updatedLastFrame = false;
	}
	ofPopMatrix();
	ofPopStyle();

	if(internalBenchmark){
		wastedTimeDrawingThisFrame += nowNanoseconds() - timeNow;
		wastedTimeAvg = wastedTimeThisFrame * 0.025f + 0.975f * wastedTimeAvg;
		wastedTimeDrawingAvg = wastedTimeDrawingThisFrame * 0.025f + 0.975f * wastedTimeDrawingAvg;
		wastedTimeThisFrame = wastedTimeDrawingThisFrame = 0;
	}
}


void ofxTimeMeasurements::beginTextBatch(){
	#ifdef USE_OFX_FONTSTASH2
	if(fontRenderer == RENDER_WITH_OFXFONTSTASH2){
		font2.beginBatch();
	}
	#endif
	#ifdef USE_OFX_FONTSTASH
	if(fontRenderer == RENDER_WITH_OFXFONTSTASH){
		font.beginBatch();
	}
	#endif
}

void ofxTimeMeasurements::endTextBatch(){
	#ifdef USE_OFX_FONTSTASH
	if(fontRenderer == RENDER_WITH_OFXFONTSTASH){
		font.endBatch();
	}
	#endif
	#ifdef USE_OFX_FONTSTASH2
	if(fontRenderer == RENDER_WITH_OFXFONTSTASH2){
		font2.endBatch();
	}
	#endif
	#ifdef USE_OFX_SLUG
	if(fontRenderer == RENDER_WITH_OFXSLUG && !slugLines.empty()){
		slugFont.drawPositionedLines(slugLines);
		slugLines.clear();
	}
	#endif
}


#if defined(USE_OFX_HISTORYPLOT)
ofxHistoryPlot* ofxTimeMeasurements::makeNewPlot(string name){

	ofxHistoryPlot * plot = new ofxHistoryPlot( NULL, name, ofGetWidth() * plotResolution, false);
	int colorID = numAllocatdPlots%(threadColorTable.size());
	plot->setColor( threadColorTable[colorID] * 1.7 );
	plot->setBackgroundColor(ofColor(0,220));
	plot->setShowNumericalInfo(true);
	plot->setRangeAuto();
	plot->setRespectBorders(true);
	plot->setLineWidth(1);
	plot->setLowerRange(0);
	plot->setCropToRect(false);
	plot->addHorizontalGuide(1000.0f/desiredFrameRate, ofColor(0,255,0, 128));
	plot->setDrawGrid(true);
	plot->setGridUnit(16);
	plot->setGridColor(ofColor(22,255));
	plot->setAutoRangeShrinksBack(true);
	plot->setShowSmoothedCurve(true);
	plot->setSmoothFilter(0.03);
	plot->setDrawFromRight(false);
	numAllocatdPlots++;
	return plot;
}
#endif

bool ofxTimeMeasurements::_keyPressed(ofKeyEventArgs &e){

	if (e.key == enableKey){
		TIME_SAMPLE_SET_ENABLED(!TIME_SAMPLE_GET_ENABLED());
	}

	if (TIME_SAMPLE_GET_ENABLED()){
		if (e.key == activateKey){
			menuActive = !menuActive;
			cantDisableSelection.clear();
		}
		if(menuActive){
			if(e.key == '+'){ setUiScale(uiScale + 0.1);}
			if(e.key == '-'){ setUiScale(MAX(uiScale - 0.1, 0.50));}
			if(e.key == '.'){ msPrecision = ofClamp(msPrecision+1, 0, 8);}
			if(e.key == ','){ msPrecision = ofClamp(msPrecision-1, 1, 8);}

		}
		
		if(e.key == 'A') averaging ^= true;  //Average Toggle
		if(e.key == 'B') internalBenchmark ^= true;  //internalBenchmark Toggle
		if(e.key == 'F') freeze ^= true;  //free measurements

		if(e.key == 'V'){ //make all timings visible!
			unordered_map<string, TimeMeasurement*>::iterator it = times.begin();
			while(it != times.end()){
				it->second->settings.visible = true;
				++it;
			}
		}

		#if defined(USE_OFX_HISTORYPLOT)
		if(e.key == 'C'){ //clear all plots!
			for(auto & p : plots){
				if(p.second) p.second->reset();
			}
		}
		#endif

		if(menuActive && e.key == 'L'){
			drawLocation = ofxTMDrawLocation(drawLocation+1);
			if(drawLocation == TIME_MEASUREMENTS_NUM_DRAW_LOCATIONS) drawLocation = ofxTMDrawLocation(0);
		}

		bool ret = false;
		if(menuActive){

			if (drawLines.size()){
				int selIndex = -1;
				for(size_t i = 0; i < drawLines.size(); i++){
					if (drawLines[i].key == selection) selIndex = i;
				}
				if(selIndex != -1){
					switch (e.key) {

						case OF_KEY_DOWN:{
							if(ofGetKeyPressed(OF_KEY_SHIFT)){ //shift + UP to grow plot heights
								#if defined(USE_OFX_HISTORYPLOT)
								plotHeight -= 10;
								plotHeight = MAX(plotHeight, 10);
								#endif
							}else{
								selIndex ++;
								if(selIndex >= drawLines.size()) selIndex = 0;
								while(drawLines[selIndex].tm == NULL){
									selIndex ++;
									if(selIndex >= drawLines.size()) selIndex = 0;
								}
								selection = drawLines[selIndex].key;
							}
						}break;

						case OF_KEY_UP:{
							if(ofGetKeyPressed(OF_KEY_SHIFT)){ //shift + DOWN to shrink plot heights
								#if defined(USE_OFX_HISTORYPLOT)
								plotHeight += 10;
								#endif
							}else{
								selIndex --;
								if(selIndex < 0 ) selIndex = (int)drawLines.size() - 1;
								while(drawLines[selIndex].tm == NULL){
									selIndex --;
									if(selIndex < 0 ) selIndex = (int)drawLines.size() - 1;
								}
								selection = drawLines[selIndex].key;
							}
						}break;

						#if defined(USE_OFX_HISTORYPLOT)
						case 'P':{
							if (!plots[selection]){
								plots[selection] = makeNewPlot(selection);
								times[selection]->settings.plotting = true;
							}else{
								times[selection]->settings.plotting ^= true;
							}
						}break;

						case 'G':
							for(auto & p : plots){
								if(p.second) p.second->reset();
							}
							allPlotsTogether ^= true;
							break;
						#endif

						case OF_KEY_RETURN:{
								if(auto * timer = drawLines[selIndex].tm){
									if(isAutomaticTiming(selection)){
										if(cantDisableSelection == selection){
											cantDisableSelection.clear();
										}else{
											cantDisableSelection = selection;
										}
									}else{
										timer->settings.enabled ^= true;
									}
								}
							}break;

						case OF_KEY_RIGHT:
							collapseExpand(selection, false); //expand
						break;

						case OF_KEY_LEFT:
							collapseExpand(selection, true ); //collapse
							break;
					}
				}
			}
			if(cantDisableSelection != selection){
				cantDisableSelection.clear();
			}
			ret = e.key != OF_KEY_ESC; //return true or false; if returning true, it stops the event chain
			//so, next listerners will not get notified
			if(ret == true && times.find(TIME_MEASUREMENTS_KEYPRESSED_KEY) != times.end() && times[TIME_MEASUREMENTS_KEYPRESSED_KEY]->measuring){
				stopMeasurement(TIME_MEASUREMENTS_KEYPRESSED_KEY, false, true); //if enabling the menu, we interrupt the following events,
																		//so we manually stop the timing as otherwise its never stopped
																		//bc the "after" kepressed event is never reached.
			}
		}
		return ret;
	}
	return false; //if TM is disabled, dont interrtup event chain
}


void ofxTimeMeasurements::collapseExpand(const string & sel, bool collapse){

	unordered_map<ThreadId, ThreadInfo>::iterator ii;

	for( ii = threadInfo.begin(); ii != threadInfo.end(); ++ii ){

		MinimalTree &tr = ii->second.tree;
		MinimalTree::Node * loc = tr.find(sel);

		if( loc ) {
			std::vector<std::pair<MinimalTree::Node*, int>> subTree;
			loc->getAllData(subTree);
			for(auto & pair : subTree){
				const std::string & key = pair.first->getData();
				times[key]->settings.visible = !collapse;
			}
		}
	}
}


string ofxTimeMeasurements::formatTime(double nanoseconds, int precision){

	double time = nanoseconds / nanosecondsPerMillisecond;
	string timeUnit = "ms";
	if (time > 1000.0f){ //if more than 1 sec
		time /= 1000.0f;
		timeUnit = "sec";
		if(time > 60.0f){ //if more than a minute
			if(time > 3600.0f){ //if more than a minute
				time /= 3600.0f;
				timeUnit = "hrs";
			}else{
				time /= 60.0f;
				timeUnit = "min";
			}
		}
	}
	return ofToString(time,  precision) + timeUnit;
}

float ofxTimeMeasurements::getPctForTM(TimeMeasurement * tm){

	if (!tm->settings.enabled){
		return 0.0f;
	}else{
		float time;
		if(!tm->updatedLastFrame) return 0.0f;
		if(tm->accumulating){
			time = tm->displayedAccumulatedNanoseconds / nanosecondsPerMillisecond;
		}else{
			time = tm->avgDuration / nanosecondsPerMillisecond;
		}
		return time / (1000.0f / desiredFrameRate);
	}
}

string ofxTimeMeasurements::getTimeStringForTM(TimeMeasurement* tm) {

	float time;
	if (tm->measuring){
		string anim;
		switch ((int(currentFrameNum * 0.2f))%6) {
			case 0: anim = "   "; break;
			case 1: anim = ".  "; break;
			case 2: anim = ".. "; break;
			case 3: anim = "..."; break;
			case 4: anim = " .."; break;
			case 5: anim = "  ."; break;
		}
		return string((currentFrameNum % 6 < 3 ) ? " >  " : "    ") +
				formatTime( nowNanoseconds() - tm->nanosecondsStart, 1) +
				anim;
	}else{

		string timeString;
		string percentStr;
		static char percentChar[64];

		if (!tm->settings.enabled){
			if(tm->ifClause){
				return "      DISABLED!";
			}else{
				return cantDisableLabel;
			}
		}else{

			if(tm->accumulating){
				timeString = formatTime(tm->displayedAccumulatedNanoseconds, msPrecision);
				time = tm->displayedAccumulatedNanoseconds / nanosecondsPerMillisecond;
			}else{
				timeString = formatTime(tm->avgDuration, msPrecision);
				time = tm->avgDuration / nanosecondsPerMillisecond;
			}

			int originalLen = (int)timeString.length();

			int expectedLen = 8;
			for(int i = 0; i < expectedLen - originalLen; i++){
				timeString = " " + timeString;
			}

			if(!drawPercentageAsGraph){
				float percent = 100.0f * time / (1000.0f / desiredFrameRate);
				bool over = false;
				if (percent > 100.0f){
					percent = 100.0f;
					over = true;
				}

				if (over){
					sprintf(percentChar, int(currentFrameNum * 0.8)%5 < 3  ? " >100": "  100");
				}else{
					sprintf(percentChar, "% 5.1f", percent);
				}
				percentStr = string(percentChar) + "%";
			}else{
				percentStr = "       ";
			}
		}
		return timeString + percentStr;
	}
}


void ofxTimeMeasurements::loadSettings(){

	//FIXME: this might get called before OF is setup, os ofToDataPath gives us weird results sometimes?
	string f = ofToDataPath(TIME_MEASUREMENTS_SETTINGS_FILENAME, true);
	ifstream myfile(f.c_str());
	string name, visible, enabled_, plotting;
	if (myfile.is_open()){

		string wholeLine;
		while (getline(myfile, wholeLine)) {
			size_t equals = wholeLine.find('=');
			if (equals == string::npos || equals == 0) continue;
			name = wholeLine.substr(0, equals);
			size_t firstBar = wholeLine.find('|', equals + 1);
			if (firstBar == string::npos) continue;
			visible = wholeLine.substr(equals + 1, firstBar - equals - 1);
			size_t secondBar = wholeLine.find('|', firstBar + 1);
			if (secondBar != string::npos) {
				enabled_ = wholeLine.substr(firstBar + 1, secondBar - firstBar - 1);
				plotting = wholeLine.substr(secondBar + 1);
			} else {
				enabled_ = wholeLine.substr(firstBar + 1);
				plotting.clear();
			}

			if(isAutomaticTiming(name)){
				visible = enabled_ = "1";
			}

			settings[name].visible = (visible == "1");
			settings[name].enabled = (enabled_ == "1");
			#if defined(USE_OFX_HISTORYPLOT)
			settings[name].plotting = (plotting == "1");
			if (settings[name].plotting) {
				ofxHistoryPlot * plot = makeNewPlot(name);
				plots[name] = plot;
			}
			#endif
		}
		myfile.close();
	}else{
		ofLogWarning("ofxTimeMeasurements") << "Unable to load Settings file " << TIME_MEASUREMENTS_SETTINGS_FILENAME;
	}
}


void ofxTimeMeasurements::saveSettings(){

	if(!ofDirectory::doesDirectoryExist(configsDir)){
		ofDirectory::createDirectory(configsDir, true, true);
	}
	ofstream myfile;
	myfile.open(ofToDataPath(TIME_MEASUREMENTS_SETTINGS_FILENAME,true).c_str());
	for( unordered_map<string, TimeMeasurement*>::iterator ii = times.begin(); ii != times.end(); ++ii ){
		string keyName = ii->first;
		bool visible = times[keyName]->settings.visible;
		bool enabled = times[keyName]->settings.enabled;
		#if defined(USE_OFX_HISTORYPLOT)
		bool plotting = times[keyName]->settings.plotting;
		#endif

		if(isAutomaticTiming(keyName)){
			visible = enabled = true;
		}

		myfile << keyName << "=" << string(visible ? "1" : "0") << "|" << string(enabled ? "1" : "0")
		#if defined(USE_OFX_HISTORYPLOT)
		<< "|" << string(plotting ? "1" : "0")
		#endif
		<< endl;
	}
	myfile.close();
}


void ofxTimeMeasurements::_appExited(ofEventArgs &e){
	if(savesSettingsOnExit) saveSettings();
	#ifdef USE_OFX_SLUG
	slugFont.clear();
	if(fontRenderer == RENDER_WITH_OFXSLUG) drawUiWithBitmapFont();
	#endif
}

#ifdef USE_OFX_FONTSTASH
void ofxTimeMeasurements::drawUiWithFontStash(string fontPath, float fontSize_){
	if(!ofIsGLProgrammableRenderer()){
		fontRenderer = RENDER_WITH_OFXFONTSTASH; fontSize = fontSize_; fontStashFile = fontPath;
		font = ofxFontStash();
		font.setup(ofToDataPath(fontPath, true), 1.0, 512, false, 0, uiScale);
		ofRectangle r = font.getBBox("M", fontSize, 0, 0);
		charW = r.width;
		charH = ceil(r.height * 1.55);
	}else{
		ofLogError("ofxTimeMeasurements") << "Can't use ofxFontStash with the Programmable Renderer!";
	}
}
#endif

#ifdef USE_OFX_FONTSTASH2
void ofxTimeMeasurements::drawUiWithFontStash2(string fontPath, float fontSize_){
	fontRenderer = RENDER_WITH_OFXFONTSTASH2; fontSize2 = fontSize_; fontStashFile2 = fontPath;
	font2 = ofxFontStash2::Fonts();
	font2.setup();
	font2.addFont("mono", ofToDataPath(fontStashFile2, true));
	ofxFontStash2::Style style = ofxFontStash2::Style("mono", fontSize2);
	ofRectangle r = font2.getTextBounds("M", style, 0, 0);
	charW = r.width;
	charH = ceil(r.height);
}
#endif

#ifdef USE_OFX_SLUG
void ofxTimeMeasurements::drawUiWithSlug(const std::string & fontPath, float fontSize){
	if(!std::isfinite(fontSize) || fontSize <= 0){
		ofLogError("ofxTimeMeasurements") << "ofxSlug requires a positive font size";
		return;
	}
	if(!slugFont.addFont("mono", fontPath)) return;

	slugStyle = ofxSlug::Style("mono", fontSize);
	charW = slugFont.parseText("M", slugStyle).front().advance;
	const auto bounds = slugFont.getTextBounds("Mp", slugStyle, 0, 0);
	charH = std::ceil(std::max(bounds.height * 1.25f, fontSize * 1.2f));
	fontRenderer = RENDER_WITH_OFXSLUG;
}
#endif

void ofxTimeMeasurements::drawUiWithBitmapFont(){
	fontRenderer = RENDER_WITH_OF_BITMAP_FONT;
	charW = 8;
	charH = TIME_MEASUREMENTS_LINE_HEIGHT;
}

void ofxTimeMeasurements::drawString(const string & text, const float & x, const float & y){

	switch (fontRenderer) {
		case RENDER_WITH_OF_BITMAP_FONT: ofDrawBitmapString(text, x, y - 2);
			break;

		#ifdef USE_OFX_FONTSTASH
		case RENDER_WITH_OFXFONTSTASH: font.drawBatch(text, fontSize, x + 2, y - charH * 0.125);
			break;
		#endif

		#ifdef USE_OFX_FONTSTASH2
		case RENDER_WITH_OFXFONTSTASH2:{
			ofxFontStash2::Style style = ofxFontStash2::Style("mono", fontSize2, ofGetStyle().color);
			font2.draw(text, style, x + 2, y - charH * 0.125);
			}
			break;
		#endif

		#ifdef USE_OFX_SLUG
		case RENDER_WITH_OFXSLUG:{
			auto style = slugStyle;
			style.color = ofGetStyle().color;
			// These rows are already laid out with spaces for column alignment.
			slugLines.push_back({x + 2, y - charH * 0.2f, slugFont.parseText(text, style)});
			break;
		}
		#endif
		default:break;
	}
}


void ofxTimeMeasurements::setUiScale(float scale){
	if(fabs(scale - uiScale) > FLT_EPSILON){
		uiScale = scale;
		#ifdef USE_OFX_FONTSTASH
		if(fontRenderer == RENDER_WITH_OFXFONTSTASH && !fontStashFile.empty()){
			drawUiWithFontStash(fontStashFile, fontSize);
		}
		#endif
	}
}



float ofxTimeMeasurements::durationForID(const string & ID){
	auto it = times.find(ID);
	if (it == times.end()) return 0.0f;
	return it->second->duration / nanosecondsPerMillisecond;
}


void ofxTimeMeasurements::setTimeAveragePercent(double p){
	if(p > 1.0) p = 1.0;
	if(p < 0.0) p = 0.0;
	if(p >= 0.99999f){
		averaging = false;
	}else{
		averaging = true;
		timeAveragePercent = p;
	}
}


void ofxTimeMeasurements::setDesiredFrameRate(float fr){
	desiredFrameRate = fr;
}


void ofxTimeMeasurements::setEnabled(bool ena){
	if(enabled && !ena){
		ofScopedLock lock(mutex);
		for(auto & entry : times){
			if(entry.second->measuring){
				entry.second->canceledByDisable = true;
			}
			entry.second->measuring = false;
			entry.second->detachedFromEvent = false;
		}
		for(auto & entry : threadInfo){
			auto & info = entry.second;
			info.activeTimings.clear();
			info.workerTiming = nullptr;
			info.workerNanosecondsThisFrame = 0;
			info.workerFrameDuration = 0.0;
		}
		previousFrameTime = 0;
	}
	enabled = ena;
}


bool ofxTimeMeasurements::getEnabled(){
	return enabled;
}


void ofxTimeMeasurements::setMsPrecision(int digits){
	msPrecision = digits;
}


float ofxTimeMeasurements::getWidth() const{
	switch(fontRenderer){
		case RENDER_WITH_OF_BITMAP_FONT: return (maxW + 1) * charW;
		case RENDER_WITH_OFXFONTSTASH:
		case RENDER_WITH_OFXFONTSTASH2:
		case RENDER_WITH_OFXSLUG: return (maxW + 0.25) * charW;
	}
	return 0.0f;
}

void ofxTimeMeasurements::drawSmoothFpsClock(float x, float y, float radius){

	static float r = 0;
	ofPushMatrix();
	ofTranslate(x, y);
	#if (OF_VERSION_MINOR <= 9)
	ofRotate(r, 0, 0, 1);
	#else
	ofRotateDeg(r, 0, 0, 1);
	#endif
	const float s = radius * 0.05f;
	const ofStyle & style = ofGetStyle();
	const float left = -s * 0.5f - (style.rectMode == OF_RECTMODE_CENTER ? radius * 0.5f : 0);
	const float top = style.rectMode == OF_RECTMODE_CENTER ? -s : -s * 0.5f;
	ofMesh hand;
	hand.setMode(style.bFill ? OF_PRIMITIVE_TRIANGLES : OF_PRIMITIVE_LINE_LOOP);
	addColoredQuad(hand, left, top, left + radius, top + s, style.color);
	hand.draw();
	ofPopMatrix();
	r+= 10;
}

#endif


