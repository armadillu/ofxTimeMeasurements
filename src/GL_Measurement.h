//
//  GL_Measurement.h
//  BaseApp
//
//  Created by Oriol Ferrer Mesià on 20/01/2017.
//
//

#pragma once
#include "ofMain.h"

#ifndef TARGET_OPENGLES

class GL_Measurement{

public:
	
	void init(){
		if (glGenQueries && glBeginQuery && glEndQuery && glGetQueryiv && glGetQueryObjectiv && glDeleteQueries){
			if ((GLEW_VERSION_3_3 || GLEW_ARB_timer_query) && glGetQueryObjectui64v && glQueryCounter){
				backend = CORE;
			}
		}
		if (backend == CORE){
			GLint counterBits = 0;
			glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &counterBits);
			if (counterBits == 0){
				backend = UNSUPPORTED;
			}
		}
		if (backend == UNSUPPORTED && glGenQueries && glBeginQuery && glEndQuery && glGetQueryiv && glGetQueryObjectiv && glDeleteQueries){
			GLint counterBits = 0;
			if (((GLEW_VERSION_3_3 || GLEW_ARB_timer_query) && glGetQueryObjectui64v) || glGetQueryObjectui64vEXT){
				glGetQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &counterBits);
				if (counterBits > 0){
					backend = glGetQueryObjectui64vEXT ? EXTENSION : CORE_ELAPSED;
				}
			}
		}
		if (backend == UNSUPPORTED){
			static bool warned = false;
			if (!warned){
				ofLogWarning("ofxTimeMeasurements") << "GPU timer queries are not supported by the current OpenGL context";
				warned = true;
			}
			return;
		}
		glGenQueries(slotCount * queriesPerSlot(), queryID);
	}

	enum class StartResult { Started, Skipped, Full };

	StartResult start(uint64_t frame, unsigned interval){
		if(backend == UNSUPPORTED || measuring || (hasSample && frame - lastFrame < interval)) return StartResult::Skipped;
		if(pending == slotCount) return StartResult::Full;
		lastFrame = frame;
		hasSample = true;
		measuring = true;
		const GLuint id = writeSlot()[0];
		if(backend == CORE){
			glQueryCounter(id, GL_TIMESTAMP);
		}else{
			glBeginQuery(GL_TIME_ELAPSED, id);
		}
		return StartResult::Started;
	}

	void stop(){
		if(backend == CORE){
			glQueryCounter(writeSlot()[1], GL_TIMESTAMP);
		}else{
			glEndQuery(GL_TIME_ELAPSED);
		}
		frames[(head + pending) % slotCount] = ofGetFrameNum();
		++pending;
		measuring = false;
	}

	// Poll in submission order. A busy GPU must never stall the render thread.
	bool readNext(uint64_t frame, uint64_t & nanoseconds){
		if(!pending || frame - frames[head] < readbackDelayFrames) return false;
		const GLuint * ids = queryID + head * queriesPerSlot();
		GLint available = GL_FALSE;
		glGetQueryObjectiv(ids[queriesPerSlot() - 1], GL_QUERY_RESULT_AVAILABLE, &available);
		if(!available) return false;

		GLuint64 result = 0;
		if(backend == CORE){
			GLuint64 startTime = 0, endTime = 0;
			glGetQueryObjectui64v(ids[0], GL_QUERY_RESULT, &startTime);
			glGetQueryObjectui64v(ids[1], GL_QUERY_RESULT, &endTime);
			result = endTime >= startTime ? endTime - startTime : 0;
		}else if(backend == CORE_ELAPSED){
			glGetQueryObjectui64v(ids[0], GL_QUERY_RESULT, &result);
		}else{
			glGetQueryObjectui64vEXT(ids[0], GL_QUERY_RESULT, &result);
		}
		nanoseconds = result;
		head = (head + 1) % slotCount;
		--pending;
		return true;
	}

	bool supportsNesting() const {return backend == CORE || backend == UNSUPPORTED;}

	GL_Measurement() = default;
	GL_Measurement(const GL_Measurement &) = delete;
	GL_Measurement & operator=(const GL_Measurement &) = delete;
	~GL_Measurement(){
		if(backend != UNSUPPORTED) glDeleteQueries(slotCount * queriesPerSlot(), queryID);
	}

private:
	enum Backend { UNSUPPORTED, CORE, CORE_ELAPSED, EXTENSION };
	Backend backend = UNSUPPORTED;
	static constexpr unsigned readbackDelayFrames = 5;
	// Submit before polling the overlay, with two extra slots for late results.
	static constexpr unsigned slotCount = readbackDelayFrames + 1 + 2;
	unsigned queriesPerSlot() const {return backend == CORE ? 2 : 1;}
	GLuint * writeSlot(){return queryID + ((head + pending) % slotCount) * queriesPerSlot();}

	GLuint queryID[slotCount * 2];
	uint64_t frames[slotCount];
	unsigned head = 0, pending = 0;
	uint64_t lastFrame = 0;
	bool measuring = false, hasSample = false;
};

#endif
